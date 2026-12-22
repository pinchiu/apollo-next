/**
 * @file tests/unit/test_apollo_telemetry_spec.cpp
 * @brief Specification-driven tests for live session telemetry, persistent history, and host stats.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <filesystem>
#include <string>

// local includes
#include <src/file_handler.h>
#include <src/session_telemetry.h>

namespace {
  struct temp_file_guard_t {
    std::filesystem::path path;

    ~temp_file_guard_t() {
      std::error_code ec;
      std::filesystem::remove(path, ec);
      std::filesystem::remove(std::filesystem::path {path.string() + ".tmp"}, ec);
    }
  };

  session_telemetry::session_history_entry_t make_entry(const std::string &uuid, const std::string &device, const std::int64_t start_unix) {
    session_telemetry::session_history_entry_t e;
    e.uuid = uuid;
    e.client_uuid = "client-" + uuid;
    e.device_name = device;
    e.app_name = "Desktop";
    e.client_ip = "192.168.1.50";
    e.codec = "HEVC";
    e.width = 2560;
    e.height = 1440;
    e.fps = 120;
    e.encoder_bitrate_kbps = 60000;
    e.audio_channels = 2;
    e.hdr = true;
    e.yuv444 = false;
    e.virtual_display = true;
    e.start_time_unix = start_unix;
    e.end_time_unix = start_unix + 600;
    e.duration_seconds = 600;
    e.frames_sent = 72000;
    e.packets_sent = 216000;
    e.bytes_sent = 450000000;
    e.idr_requests = 2;
    e.client_reported_losses = 5;
    e.avg_encode_latency_ms = 3.2;
    e.peak_encode_latency_ms = 9.5;
    return e;
  }
}  // namespace

TEST(ApolloTelemetrySpecTest, MetricsAccumulateVideoFramesLatencyAndLossesCorrectly) {
  session_telemetry::session_metrics_t metrics;

  EXPECT_EQ(metrics.frames_sent.load(), 0u);
  EXPECT_DOUBLE_EQ(metrics.avg_encode_latency_ms(), 0.0);
  EXPECT_DOUBLE_EQ(metrics.latest_encode_latency_ms(), 0.0);
  EXPECT_DOUBLE_EQ(metrics.peak_encode_latency_ms(), 0.0);

  // Latency is in 0.1 ms units: 25 => 2.5 ms, 75 => 7.5 ms, 50 => 5.0 ms (avg 5.0, peak 7.5, latest 5.0)
  metrics.record_video_frame(12000, 10, 1, 25);
  metrics.record_video_frame(18000, 15, 2, 75);
  metrics.record_video_frame(15000, 12, 3, 50);
  // Zero latency sample must not dilute average or overwrite latest latency.
  metrics.record_video_frame(5000, 4, 4, 0);

  EXPECT_EQ(metrics.frames_sent.load(), 4u);
  EXPECT_EQ(metrics.packets_sent.load(), 41u);
  EXPECT_EQ(metrics.bytes_sent.load(), 50000u);
  EXPECT_EQ(metrics.last_frame_index.load(), 4u);
  EXPECT_DOUBLE_EQ(metrics.latest_encode_latency_ms(), 5.0);
  EXPECT_DOUBLE_EQ(metrics.avg_encode_latency_ms(), 5.0);
  EXPECT_DOUBLE_EQ(metrics.peak_encode_latency_ms(), 7.5);

  metrics.record_client_loss(-3);
  metrics.record_client_loss(0);
  metrics.record_client_loss(4);
  metrics.record_client_loss(6);
  EXPECT_EQ(metrics.client_reported_losses.load(), 10u);

  metrics.record_idr_request();
  metrics.record_idr_request();
  metrics.record_invalidate_ref();
  EXPECT_EQ(metrics.idr_requests.load(), 2u);
  EXPECT_EQ(metrics.invalidate_ref_count.load(), 1u);
}

TEST(ApolloTelemetrySpecTest, CodecNameMappingCoversAllGameStreamFormats) {
  EXPECT_EQ(session_telemetry::codec_name_from_video_format(0), "H.264");
  EXPECT_EQ(session_telemetry::codec_name_from_video_format(1), "HEVC");
  EXPECT_EQ(session_telemetry::codec_name_from_video_format(2), "AV1");
  EXPECT_EQ(session_telemetry::codec_name_from_video_format(99), "Unknown");
}

TEST(ApolloTelemetrySpecTest, CpuPercentComputationClampsAndHandlesCounterWrap) {
  EXPECT_DOUBLE_EQ(session_telemetry::compute_cpu_percent({100, 200}, {100, 200}), 0.0);
  EXPECT_DOUBLE_EQ(session_telemetry::compute_cpu_percent({100, 200}, {50, 100}), 0.0);
  EXPECT_DOUBLE_EQ(session_telemetry::compute_cpu_percent({100, 200}, {200, 300}), 0.0);
  EXPECT_DOUBLE_EQ(session_telemetry::compute_cpu_percent({100, 200}, {100, 300}), 100.0);
  EXPECT_DOUBLE_EQ(session_telemetry::compute_cpu_percent({100, 200}, {175, 300}), 25.0);
}

TEST(ApolloTelemetrySpecTest, SessionHistoryPersistsNewestFirstEnforcesCapAndSurvivesReload) {
  const temp_file_guard_t guard {
    std::filesystem::temp_directory_path() / "apollo_spec_session_history_test.json"
  };
  std::error_code ec;
  std::filesystem::remove(guard.path, ec);

  {
    session_telemetry::session_history_store_t store {guard.path, 3};
    store.record(make_entry("s1", "Deck", 1000));
    store.record(make_entry("s2", "Laptop", 2000));
    store.record(make_entry("s3", "Phone", 3000));
    store.record(make_entry("s4", "TV", 4000));

    ASSERT_EQ(store.size(), 3u);
    const auto all = store.list(10, 0);
    ASSERT_EQ(all.size(), 3u);
    EXPECT_EQ(all[0].uuid, "s4");
    EXPECT_EQ(all[1].uuid, "s3");
    EXPECT_EQ(all[2].uuid, "s2");

    // Pagination offset/limit
    const auto page = store.list(1, 1);
    ASSERT_EQ(page.size(), 1u);
    EXPECT_EQ(page[0].uuid, "s3");
  }

  // Reload from disk in a fresh store instance
  {
    session_telemetry::session_history_store_t reloaded {guard.path, 3};
    ASSERT_EQ(reloaded.size(), 3u);
    const auto all = reloaded.list(10, 0);
    EXPECT_EQ(all[0].uuid, "s4");
    EXPECT_EQ(all[0].device_name, "TV");
    EXPECT_TRUE(all[0].hdr);
    EXPECT_TRUE(all[0].virtual_display);

    EXPECT_TRUE(reloaded.remove("s3"));
    EXPECT_FALSE(reloaded.remove("nonexistent"));
    EXPECT_EQ(reloaded.size(), 2u);

    reloaded.clear();
    EXPECT_EQ(reloaded.size(), 0u);
  }

  {
    session_telemetry::session_history_store_t after_clear {guard.path, 3};
    EXPECT_EQ(after_clear.size(), 0u);
  }
}

TEST(ApolloTelemetrySpecTest, SessionHistoryRecoversGracefullyFromCorruptJson) {
  const temp_file_guard_t guard {
    std::filesystem::temp_directory_path() / "apollo_spec_session_history_corrupt.json"
  };
  ASSERT_EQ(file_handler::write_file(guard.path.string().c_str(), "{corrupt json!!!"), 0);

  session_telemetry::session_history_store_t store {guard.path, 10};
  EXPECT_EQ(store.size(), 0u);

  store.record(make_entry("recovered-1", "Moonlight-PC", 5000));
  EXPECT_EQ(store.size(), 1u);
  EXPECT_EQ(store.list(5, 0)[0].uuid, "recovered-1");
}

TEST(ApolloTelemetrySpecTest, LiveAndHostTelemetryJsonSchemasContainRequiredFields) {
  session_telemetry::live_session_info_t live;
  live.uuid = "live-123";
  live.client_uuid = "client-abc";
  live.device_name = "Steam Deck OLED";
  live.app_name = "Desktop";
  live.client_ip = "192.168.1.99";
  live.codec = "AV1";
  live.state = "RUNNING";
  live.width = 1280;
  live.height = 800;
  live.fps = 90;
  live.encoder_bitrate_kbps = 40000;
  live.hdr = true;
  live.virtual_display = true;

  const auto live_json = session_telemetry::to_json(live);
  EXPECT_EQ(live_json.at("uuid"), "live-123");
  EXPECT_EQ(live_json.at("device_name"), "Steam Deck OLED");
  EXPECT_EQ(live_json.at("codec"), "AV1");
  EXPECT_TRUE(live_json.at("hdr").get<bool>());
  EXPECT_TRUE(live_json.at("virtual_display").get<bool>());
  EXPECT_TRUE(live_json.contains("encode_latency_ms"));
  EXPECT_TRUE(live_json.contains("client_reported_losses"));
  EXPECT_TRUE(live_json.contains("uptime_seconds"));

  const auto stats = session_telemetry::sample_host_stats();
  EXPECT_GE(stats.cpu_percent, 0.0);
  EXPECT_LE(stats.cpu_percent, 100.0);
  EXPECT_GE(stats.memory_percent, 0.0);
  EXPECT_LE(stats.memory_percent, 100.0);
  EXPECT_GT(stats.timestamp_unix, 0);

  const auto stats_json = session_telemetry::to_json(stats);
  EXPECT_TRUE(stats_json.at("status").get<bool>());
  EXPECT_TRUE(stats_json.contains("cpu_percent"));
  EXPECT_TRUE(stats_json.contains("memory_used_mb"));
  EXPECT_TRUE(stats_json.contains("memory_total_mb"));
  EXPECT_TRUE(stats_json.contains("gpu_name"));
  EXPECT_TRUE(stats_json.contains("gpu_percent"));
  EXPECT_TRUE(stats_json.contains("vram_used_mb"));
  EXPECT_TRUE(stats_json.contains("vram_total_mb"));
}
