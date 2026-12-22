/**
 * @file src/session_telemetry.h
 * @brief Live RTSP session telemetry, persistent session history, and host CPU/GPU/RAM monitoring.
 */
#pragma once

// standard includes
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// lib includes
#include <nlohmann/json.hpp>

namespace session_telemetry {
  constexpr std::size_t MAX_HISTORY_ENTRIES = 100;  ///< Maximum persisted session history records.

  /**
   * @brief Lock-free hot-path counters updated by video and control streaming threads.
   */
  struct session_metrics_t {
    std::atomic<std::uint64_t> frames_sent {0};  ///< Total video frames sent.
    std::atomic<std::uint64_t> packets_sent {0};  ///< Total RTP/FEC video packets sent.
    std::atomic<std::uint64_t> bytes_sent {0};  ///< Total video payload bytes sent.
    std::atomic<std::uint64_t> idr_requests {0};  ///< Client IDR frame requests received.
    std::atomic<std::uint64_t> invalidate_ref_count {0};  ///< Reference frame invalidation requests received.
    std::atomic<std::uint64_t> client_reported_losses {0};  ///< Cumulative client-reported packet losses.
    std::atomic<std::uint64_t> last_frame_index {0};  ///< Most recently sent video frame index.
    std::atomic<std::uint32_t> encode_latency_tenth_ms {0};  ///< Latest frame encode latency in 0.1 ms units.
    std::atomic<std::uint64_t> latency_samples {0};  ///< Number of non-zero latency observations.
    std::atomic<std::uint64_t> latency_sum_tenth_ms {0};  ///< Sum of latency observations in 0.1 ms units.
    std::atomic<std::uint32_t> peak_latency_tenth_ms {0};  ///< Peak observed encode latency in 0.1 ms units.

    /**
     * @brief Record one encoded video frame sent to the client.
     *
     * @param payload_bytes Encoded video payload size in bytes.
     * @param packet_count Number of UDP packets emitted for this frame.
     * @param frame_index Monotonic frame index.
     * @param latency_tenth_ms Encode processing latency in 0.1 ms units (0 if unavailable).
     */
    void record_video_frame(std::uint64_t payload_bytes, std::uint64_t packet_count, std::uint64_t frame_index, std::uint32_t latency_tenth_ms);

    /**
     * @brief Record a client-reported packet loss count.
     *
     * @param loss_count Number of lost packets reported by the client.
     */
    void record_client_loss(std::int32_t loss_count);

    /**
     * @brief Record an IDR frame request from the client.
     */
    void record_idr_request();

    /**
     * @brief Record a reference-frame invalidation request from the client.
     */
    void record_invalidate_ref();

    /**
     * @brief Return the average encode latency in milliseconds.
     *
     * @return Average encode latency in ms, or 0.0 when no samples were recorded.
     */
    double avg_encode_latency_ms() const;

    /**
     * @brief Return the latest encode latency in milliseconds.
     *
     * @return Latest encode latency in ms.
     */
    double latest_encode_latency_ms() const;

    /**
     * @brief Return the peak observed encode latency in milliseconds.
     *
     * @return Peak encode latency in ms.
     */
    double peak_encode_latency_ms() const;
  };

  /**
   * @brief Point-in-time snapshot of an active Moonlight/RTSP streaming session.
   */
  struct live_session_info_t {
    std::string uuid;  ///< Unique identifier for this live stream session.
    std::string client_uuid;  ///< Persistent paired client UUID when known.
    std::string device_name;  ///< Friendly client device name.
    std::string app_name;  ///< Active application name being streamed.
    std::string client_ip;  ///< Remote peer IP address.
    std::string codec;  ///< Human-readable codec name (H.264, HEVC, AV1).
    std::string state;  ///< Session lifecycle state (STARTING, RUNNING, STOPPING, STOPPED).
    int width {0};  ///< Stream width in pixels.
    int height {0};  ///< Stream height in pixels.
    int fps {0};  ///< Requested stream frame rate.
    int encoder_bitrate_kbps {0};  ///< Configured video encoder bitrate in kbps.
    int video_format {0};  ///< Raw GameStream video format code.
    int audio_channels {2};  ///< Negotiated audio channel count.
    bool hdr {false};  ///< True when 10-bit HDR streaming is active.
    bool yuv444 {false};  ///< True when 4:4:4 chroma subsampling is active.
    bool virtual_display {false};  ///< True when the session uses a virtual display.
    std::uint64_t frames_sent {0};  ///< Total video frames sent.
    std::uint64_t packets_sent {0};  ///< Total video packets sent.
    std::uint64_t bytes_sent {0};  ///< Total video payload bytes sent.
    std::uint64_t idr_requests {0};  ///< IDR frame requests received.
    std::uint64_t invalidate_ref_count {0};  ///< Reference-frame invalidations received.
    std::uint64_t client_reported_losses {0};  ///< Client-reported packet losses.
    std::uint64_t last_frame_index {0};  ///< Latest frame index sent.
    double encode_latency_ms {0.0};  ///< Latest encode latency in ms.
    double avg_encode_latency_ms {0.0};  ///< Session average encode latency in ms.
    double peak_encode_latency_ms {0.0};  ///< Session peak encode latency in ms.
    std::int64_t start_time_unix {0};  ///< Session start Unix timestamp (seconds).
    std::int64_t uptime_seconds {0};  ///< Elapsed seconds since session start.
  };

  /**
   * @brief Persisted summary record for a completed streaming session.
   */
  struct session_history_entry_t {
    std::string uuid;  ///< Unique session identifier.
    std::string client_uuid;  ///< Persistent paired client UUID when known.
    std::string device_name;  ///< Friendly client device name.
    std::string app_name;  ///< Streamed application name.
    std::string client_ip;  ///< Remote peer IP address.
    std::string codec;  ///< Codec name (H.264, HEVC, AV1).
    int width {0};  ///< Stream width in pixels.
    int height {0};  ///< Stream height in pixels.
    int fps {0};  ///< Target frame rate.
    int encoder_bitrate_kbps {0};  ///< Video bitrate in kbps.
    int audio_channels {2};  ///< Audio channel count.
    bool hdr {false};  ///< Whether HDR was enabled.
    bool yuv444 {false};  ///< Whether 4:4:4 chroma was enabled.
    bool virtual_display {false};  ///< Whether a virtual display was used.
    std::int64_t start_time_unix {0};  ///< Start Unix timestamp (seconds).
    std::int64_t end_time_unix {0};  ///< End Unix timestamp (seconds).
    std::int64_t duration_seconds {0};  ///< Total duration in seconds.
    std::uint64_t frames_sent {0};  ///< Total video frames sent.
    std::uint64_t packets_sent {0};  ///< Total video packets sent.
    std::uint64_t bytes_sent {0};  ///< Total video bytes sent.
    std::uint64_t idr_requests {0};  ///< Total IDR requests.
    std::uint64_t client_reported_losses {0};  ///< Total client-reported packet losses.
    double avg_encode_latency_ms {0.0};  ///< Average encode latency in ms.
    double peak_encode_latency_ms {0.0};  ///< Peak encode latency in ms.
  };

  /**
   * @brief Point-in-time host CPU, RAM, and GPU telemetry snapshot.
   */
  struct host_stats_snapshot_t {
    double cpu_percent {0.0};  ///< System CPU utilization percentage [0, 100].
    std::uint64_t memory_used_mb {0};  ///< Used system RAM in MiB.
    std::uint64_t memory_total_mb {0};  ///< Total system RAM in MiB.
    double memory_percent {0.0};  ///< RAM utilization percentage [0, 100].
    std::string gpu_name;  ///< Detected GPU adapter name, if available.
    std::optional<double> gpu_percent;  ///< GPU core busy percentage [0, 100], if supported.
    std::uint64_t vram_used_mb {0};  ///< Used GPU VRAM in MiB, if supported.
    std::uint64_t vram_total_mb {0};  ///< Total/budget GPU VRAM in MiB, if supported.
    std::optional<double> gpu_temp_c;  ///< GPU temperature in Celsius, if supported.
    std::int64_t timestamp_unix {0};  ///< Snapshot Unix timestamp (seconds).
  };

  /**
   * @brief Raw CPU tick counters used to compute CPU utilization deltas.
   */
  struct cpu_ticks_t {
    std::uint64_t idle {0};  ///< Idle ticks.
    std::uint64_t total {0};  ///< Total ticks (idle + busy).
  };

  /**
   * @brief Convert a GameStream video_format integer into a human-readable codec name.
   *
   * @param video_format GameStream video_format enum value (0=H.264, 1=HEVC, 2=AV1).
   * @return Codec string ("H.264", "HEVC", "AV1", or "Unknown").
   */
  std::string codec_name_from_video_format(int video_format);

  /**
   * @brief Compute CPU utilization percentage [0, 100] from two tick snapshots.
   *
   * @param prev Previous tick snapshot.
   * @param curr Current tick snapshot.
   * @return Clamped CPU usage percentage in [0.0, 100.0].
   */
  double compute_cpu_percent(const cpu_ticks_t &prev, const cpu_ticks_t &curr);

  /**
   * @brief Serialize a live session snapshot to JSON.
   */
  nlohmann::json to_json(const live_session_info_t &info);

  /**
   * @brief Serialize a completed session history entry to JSON.
   */
  nlohmann::json to_json(const session_history_entry_t &entry);

  /**
   * @brief Deserialize a completed session history entry from JSON.
   */
  std::optional<session_history_entry_t> history_entry_from_json(const nlohmann::json &j);

  /**
   * @brief Serialize a host telemetry snapshot to JSON.
   */
  nlohmann::json to_json(const host_stats_snapshot_t &stats);

  /**
   * @brief Thread-safe persistent store for completed streaming session summaries.
   */
  class session_history_store_t {
  public:
    /**
     * @brief Construct a store backed by the given JSON file path.
     *
     * @param storage_path Path to the JSON persistence file.
     * @param max_entries Maximum number of entries retained (newest first).
     */
    explicit session_history_store_t(std::filesystem::path storage_path, std::size_t max_entries = MAX_HISTORY_ENTRIES);

    /**
     * @brief Append a completed session entry (stored newest-first) and persist to disk.
     *
     * @param entry Completed session summary.
     */
    void record(session_history_entry_t entry);

    /**
     * @brief Return a paginated slice of history entries ordered newest-first.
     *
     * @param limit Maximum number of entries to return.
     * @param offset Number of newest entries to skip.
     * @return Vector of matching history entries.
     */
    std::vector<session_history_entry_t> list(std::size_t limit = MAX_HISTORY_ENTRIES, std::size_t offset = 0) const;

    /**
     * @brief Return total number of stored history entries.
     */
    std::size_t size() const;

    /**
     * @brief Remove a single history entry by UUID and persist to disk.
     *
     * @param uuid Session UUID to remove.
     * @return True if an entry was found and removed.
     */
    bool remove(std::string_view uuid);

    /**
     * @brief Clear all stored history entries and persist to disk.
     */
    void clear();

  private:
    void load_unlocked();
    void save_unlocked() const;

    mutable std::mutex mutex_;  ///< Guards entries_ and disk persistence.
    std::filesystem::path storage_path_;  ///< Path to session_history.json.
    std::size_t max_entries_;  ///< Retention cap.
    std::vector<session_history_entry_t> entries_;  ///< Newest-first session records.
    bool loaded_ {false};  ///< Lazy-load guard.
  };

  /**
   * @brief Access the process-wide default session history store.
   */
  session_history_store_t &global_history();

  /**
   * @brief Record a completed live session snapshot into the global history store.
   *
   * @param live Final live session snapshot captured on session end.
   */
  void record_completed_session(const live_session_info_t &live);

  /**
   * @brief Sample current host CPU, RAM, and GPU telemetry using lightweight OS-native APIs.
   *
   * @return Current host_stats_snapshot_t.
   */
  host_stats_snapshot_t sample_host_stats();
}  // namespace session_telemetry
