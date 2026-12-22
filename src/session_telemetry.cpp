/**
 * @file src/session_telemetry.cpp
 * @brief Implementation of live session telemetry, persistent session history, and host stats.
 */

// header include
#include "session_telemetry.h"

// standard includes
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#ifdef _WIN32
// clang-format off
  #include <windows.h>
  #include <dxgi1_4.h>
  #include <wrl/client.h>
// clang-format on
#elif defined(__APPLE__)
  #include <mach/mach.h>
  #include <sys/sysctl.h>
#endif

// local includes
#include "file_handler.h"
#include "logging.h"
#include "platform/common.h"

using namespace std::literals;

namespace session_telemetry {
  namespace {
    std::int64_t unix_now_seconds() {
      return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch()
      )
        .count();
    }

    double round_one_decimal(const double value) {
      return std::round(value * 10.0) / 10.0;
    }

#ifdef __linux__
    std::optional<cpu_ticks_t> read_linux_cpu_ticks() {
      std::ifstream file("/proc/stat");
      if (!file.is_open()) {
        return std::nullopt;
      }

      std::string label;
      std::uint64_t user = 0;
      std::uint64_t nice = 0;
      std::uint64_t system = 0;
      std::uint64_t idle = 0;
      std::uint64_t iowait = 0;
      std::uint64_t irq = 0;
      std::uint64_t softirq = 0;
      std::uint64_t steal = 0;
      if (!(file >> label >> user >> nice >> system >> idle) || label != "cpu") {
        return std::nullopt;
      }
      file >> iowait >> irq >> softirq >> steal;

      const std::uint64_t idle_all = idle + iowait;
      const std::uint64_t total = user + nice + system + idle_all + irq + softirq + steal;
      return cpu_ticks_t {idle_all, total};
    }

    void read_linux_memory(host_stats_snapshot_t &stats) {
      std::ifstream file("/proc/meminfo");
      if (!file.is_open()) {
        return;
      }

      std::uint64_t mem_total_kb = 0;
      std::uint64_t mem_available_kb = 0;
      std::uint64_t mem_free_kb = 0;
      std::string line;
      while (std::getline(file, line)) {
        std::istringstream iss(line);
        std::string key;
        std::uint64_t val = 0;
        if (!(iss >> key >> val)) {
          continue;
        }
        if (key == "MemTotal:") {
          mem_total_kb = val;
        } else if (key == "MemAvailable:") {
          mem_available_kb = val;
        } else if (key == "MemFree:") {
          mem_free_kb = val;
        }
      }

      if (mem_total_kb == 0) {
        return;
      }
      const std::uint64_t avail_kb = mem_available_kb > 0 ? mem_available_kb : mem_free_kb;
      const std::uint64_t used_kb = mem_total_kb > avail_kb ? (mem_total_kb - avail_kb) : 0;
      stats.memory_total_mb = mem_total_kb / 1024;
      stats.memory_used_mb = used_kb / 1024;
      stats.memory_percent = round_one_decimal(
        std::clamp(static_cast<double>(used_kb) * 100.0 / static_cast<double>(mem_total_kb), 0.0, 100.0)
      );
    }

    std::optional<std::uint64_t> read_uint64_file(const std::filesystem::path &path) {
      std::ifstream file(path);
      if (!file.is_open()) {
        return std::nullopt;
      }
      std::uint64_t val = 0;
      if (!(file >> val)) {
        return std::nullopt;
      }
      return val;
    }

    void read_linux_gpu(host_stats_snapshot_t &stats) {
      std::error_code ec;
      const std::filesystem::path drm_root("/sys/class/drm");
      if (!std::filesystem::exists(drm_root, ec)) {
        return;
      }

      for (const auto &entry : std::filesystem::directory_iterator(drm_root, ec)) {
        const auto name = entry.path().filename().string();
        if (name.rfind("card", 0) != 0 || name.find('-') != std::string::npos) {
          continue;
        }
        const auto dev_dir = entry.path() / "device";
        const auto busy = read_uint64_file(dev_dir / "gpu_busy_percent");
        const auto vram_used = read_uint64_file(dev_dir / "mem_info_vram_used");
        const auto vram_total = read_uint64_file(dev_dir / "mem_info_vram_total");
        if (!busy && !vram_total) {
          continue;
        }

        stats.gpu_name = name;
        if (busy) {
          stats.gpu_percent = round_one_decimal(std::clamp(static_cast<double>(*busy), 0.0, 100.0));
        }
        if (vram_used) {
          stats.vram_used_mb = *vram_used / (1024ULL * 1024ULL);
        }
        if (vram_total) {
          stats.vram_total_mb = *vram_total / (1024ULL * 1024ULL);
        }

        const auto hwmon_dir = dev_dir / "hwmon";
        if (std::filesystem::exists(hwmon_dir, ec)) {
          for (const auto &hw : std::filesystem::directory_iterator(hwmon_dir, ec)) {
            if (const auto temp_mc = read_uint64_file(hw.path() / "temp1_input")) {
              stats.gpu_temp_c = round_one_decimal(static_cast<double>(*temp_mc) / 1000.0);
              break;
            }
          }
        }
        break;
      }
    }
#elif defined(_WIN32)
    std::optional<cpu_ticks_t> read_windows_cpu_ticks() {
      FILETIME idle_ft {};
      FILETIME kernel_ft {};
      FILETIME user_ft {};
      if (!GetSystemTimes(&idle_ft, &kernel_ft, &user_ft)) {
        return std::nullopt;
      }
      auto to_u64 = [](const FILETIME &ft) -> std::uint64_t {
        return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
      };
      const std::uint64_t idle = to_u64(idle_ft);
      const std::uint64_t total = to_u64(kernel_ft) + to_u64(user_ft);
      return cpu_ticks_t {idle, total};
    }

    void read_windows_memory(host_stats_snapshot_t &stats) {
      MEMORYSTATUSEX status {};
      status.dwLength = sizeof(status);
      if (!GlobalMemoryStatusEx(&status) || status.ullTotalPhys == 0) {
        return;
      }
      const std::uint64_t total_mb = status.ullTotalPhys / (1024ULL * 1024ULL);
      const std::uint64_t avail_mb = status.ullAvailPhys / (1024ULL * 1024ULL);
      const std::uint64_t used_mb = total_mb > avail_mb ? (total_mb - avail_mb) : 0;
      stats.memory_total_mb = total_mb;
      stats.memory_used_mb = used_mb;
      stats.memory_percent = round_one_decimal(
        std::clamp(static_cast<double>(used_mb) * 100.0 / static_cast<double>(total_mb), 0.0, 100.0)
      );
    }

    std::string wide_to_utf8(const wchar_t *src) {
      if (!src || *src == L'\0') {
        return {};
      }
      const int len = WideCharToMultiByte(CP_UTF8, 0, src, -1, nullptr, 0, nullptr, nullptr);
      if (len <= 1) {
        return {};
      }
      std::string out(static_cast<std::size_t>(len - 1), '\0');
      WideCharToMultiByte(CP_UTF8, 0, src, -1, out.data(), len, nullptr, nullptr);
      return out;
    }

    void read_windows_gpu(host_stats_snapshot_t &stats) {
      Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
      if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory) {
        return;
      }

      Microsoft::WRL::ComPtr<IDXGIAdapter1> best_adapter;
      DXGI_ADAPTER_DESC1 best_desc {};
      std::size_t best_vram = 0;

      for (UINT idx = 0;; ++idx) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(idx, &adapter) == DXGI_ERROR_NOT_FOUND) {
          break;
        }
        DXGI_ADAPTER_DESC1 desc {};
        if (FAILED(adapter->GetDesc1(&desc))) {
          continue;
        }
        if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
          continue;
        }
        if (!best_adapter || desc.DedicatedVideoMemory > best_vram) {
          best_adapter = adapter;
          best_desc = desc;
          best_vram = desc.DedicatedVideoMemory;
        }
      }

      if (!best_adapter) {
        return;
      }

      stats.gpu_name = wide_to_utf8(best_desc.Description);
      stats.vram_total_mb = best_desc.DedicatedVideoMemory / (1024ULL * 1024ULL);

      Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter3;
      if (SUCCEEDED(best_adapter.As(&adapter3)) && adapter3) {
        DXGI_QUERY_VIDEO_MEMORY_INFO mem_info {};
        if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &mem_info))) {
          stats.vram_used_mb = mem_info.CurrentUsage / (1024ULL * 1024ULL);
          if (mem_info.Budget > 0 && stats.vram_total_mb == 0) {
            stats.vram_total_mb = mem_info.Budget / (1024ULL * 1024ULL);
          }
          if (stats.vram_total_mb > 0) {
            stats.gpu_percent = round_one_decimal(
              std::clamp(static_cast<double>(stats.vram_used_mb) * 100.0 / static_cast<double>(stats.vram_total_mb), 0.0, 100.0)
            );
          }
        }
      }
    }
#elif defined(__APPLE__)
    void read_macos_memory(host_stats_snapshot_t &stats) {
      std::uint64_t mem_bytes = 0;
      std::size_t size = sizeof(mem_bytes);
      if (sysctlbyname("hw.memsize", &mem_bytes, &size, nullptr, 0) == 0 && mem_bytes > 0) {
        stats.memory_total_mb = mem_bytes / (1024ULL * 1024ULL);
      }
    }
#endif
  }  // namespace

  void session_metrics_t::record_video_frame(
    const std::uint64_t payload_bytes,
    const std::uint64_t packet_count,
    const std::uint64_t frame_index,
    const std::uint32_t latency_tenth_ms
  ) {
    frames_sent.fetch_add(1, std::memory_order_relaxed);
    packets_sent.fetch_add(packet_count, std::memory_order_relaxed);
    bytes_sent.fetch_add(payload_bytes, std::memory_order_relaxed);
    last_frame_index.store(frame_index, std::memory_order_relaxed);

    if (latency_tenth_ms > 0) {
      encode_latency_tenth_ms.store(latency_tenth_ms, std::memory_order_relaxed);
      latency_samples.fetch_add(1, std::memory_order_relaxed);
      latency_sum_tenth_ms.fetch_add(latency_tenth_ms, std::memory_order_relaxed);

      auto current_peak = peak_latency_tenth_ms.load(std::memory_order_relaxed);
      while (latency_tenth_ms > current_peak &&
             !peak_latency_tenth_ms.compare_exchange_weak(current_peak, latency_tenth_ms, std::memory_order_relaxed)) {
      }
    }
  }

  void session_metrics_t::record_client_loss(const std::int32_t loss_count) {
    if (loss_count > 0) {
      client_reported_losses.fetch_add(static_cast<std::uint64_t>(loss_count), std::memory_order_relaxed);
    }
  }

  void session_metrics_t::record_idr_request() {
    idr_requests.fetch_add(1, std::memory_order_relaxed);
  }

  void session_metrics_t::record_invalidate_ref() {
    invalidate_ref_count.fetch_add(1, std::memory_order_relaxed);
  }

  double session_metrics_t::avg_encode_latency_ms() const {
    const auto samples = latency_samples.load(std::memory_order_relaxed);
    if (samples == 0) {
      return 0.0;
    }
    const auto sum = latency_sum_tenth_ms.load(std::memory_order_relaxed);
    return round_one_decimal(static_cast<double>(sum) / (10.0 * static_cast<double>(samples)));
  }

  double session_metrics_t::latest_encode_latency_ms() const {
    return round_one_decimal(static_cast<double>(encode_latency_tenth_ms.load(std::memory_order_relaxed)) / 10.0);
  }

  double session_metrics_t::peak_encode_latency_ms() const {
    return round_one_decimal(static_cast<double>(peak_latency_tenth_ms.load(std::memory_order_relaxed)) / 10.0);
  }

  std::string codec_name_from_video_format(const int video_format) {
    switch (video_format) {
      case 0:
        return "H.264";
      case 1:
        return "HEVC";
      case 2:
        return "AV1";
      default:
        return "Unknown";
    }
  }

  double compute_cpu_percent(const cpu_ticks_t &prev, const cpu_ticks_t &curr) {
    if (curr.total <= prev.total) {
      return 0.0;
    }
    const std::uint64_t total_delta = curr.total - prev.total;
    const std::uint64_t idle_delta = curr.idle >= prev.idle ? (curr.idle - prev.idle) : 0;
    const std::uint64_t busy_delta = total_delta > idle_delta ? (total_delta - idle_delta) : 0;
    return round_one_decimal(
      std::clamp(static_cast<double>(busy_delta) * 100.0 / static_cast<double>(total_delta), 0.0, 100.0)
    );
  }

  nlohmann::json to_json(const live_session_info_t &info) {
    return nlohmann::json {
      {"uuid", info.uuid},
      {"client_uuid", info.client_uuid},
      {"device_name", info.device_name},
      {"app_name", info.app_name},
      {"client_ip", info.client_ip},
      {"codec", info.codec},
      {"state", info.state},
      {"width", info.width},
      {"height", info.height},
      {"fps", info.fps},
      {"encoder_bitrate_kbps", info.encoder_bitrate_kbps},
      {"video_format", info.video_format},
      {"audio_channels", info.audio_channels},
      {"hdr", info.hdr},
      {"yuv444", info.yuv444},
      {"virtual_display", info.virtual_display},
      {"frames_sent", info.frames_sent},
      {"packets_sent", info.packets_sent},
      {"bytes_sent", info.bytes_sent},
      {"idr_requests", info.idr_requests},
      {"invalidate_ref_count", info.invalidate_ref_count},
      {"client_reported_losses", info.client_reported_losses},
      {"last_frame_index", info.last_frame_index},
      {"encode_latency_ms", info.encode_latency_ms},
      {"avg_encode_latency_ms", info.avg_encode_latency_ms},
      {"peak_encode_latency_ms", info.peak_encode_latency_ms},
      {"start_time_unix", info.start_time_unix},
      {"uptime_seconds", info.uptime_seconds},
    };
  }

  nlohmann::json to_json(const session_history_entry_t &entry) {
    return nlohmann::json {
      {"uuid", entry.uuid},
      {"client_uuid", entry.client_uuid},
      {"device_name", entry.device_name},
      {"app_name", entry.app_name},
      {"client_ip", entry.client_ip},
      {"codec", entry.codec},
      {"width", entry.width},
      {"height", entry.height},
      {"fps", entry.fps},
      {"encoder_bitrate_kbps", entry.encoder_bitrate_kbps},
      {"audio_channels", entry.audio_channels},
      {"hdr", entry.hdr},
      {"yuv444", entry.yuv444},
      {"virtual_display", entry.virtual_display},
      {"start_time_unix", entry.start_time_unix},
      {"end_time_unix", entry.end_time_unix},
      {"duration_seconds", entry.duration_seconds},
      {"frames_sent", entry.frames_sent},
      {"packets_sent", entry.packets_sent},
      {"bytes_sent", entry.bytes_sent},
      {"idr_requests", entry.idr_requests},
      {"client_reported_losses", entry.client_reported_losses},
      {"avg_encode_latency_ms", entry.avg_encode_latency_ms},
      {"peak_encode_latency_ms", entry.peak_encode_latency_ms},
    };
  }

  std::optional<session_history_entry_t> history_entry_from_json(const nlohmann::json &j) {
    if (!j.is_object() || !j.contains("uuid") || !j["uuid"].is_string()) {
      return std::nullopt;
    }

    session_history_entry_t entry;
    entry.uuid = j.value("uuid", ""s);
    if (entry.uuid.empty()) {
      return std::nullopt;
    }
    entry.client_uuid = j.value("client_uuid", ""s);
    entry.device_name = j.value("device_name", ""s);
    entry.app_name = j.value("app_name", ""s);
    entry.client_ip = j.value("client_ip", ""s);
    entry.codec = j.value("codec", "Unknown"s);
    entry.width = j.value("width", 0);
    entry.height = j.value("height", 0);
    entry.fps = j.value("fps", 0);
    entry.encoder_bitrate_kbps = j.value("encoder_bitrate_kbps", 0);
    entry.audio_channels = j.value("audio_channels", 2);
    entry.hdr = j.value("hdr", false);
    entry.yuv444 = j.value("yuv444", false);
    entry.virtual_display = j.value("virtual_display", false);
    entry.start_time_unix = j.value("start_time_unix", std::int64_t {0});
    entry.end_time_unix = j.value("end_time_unix", std::int64_t {0});
    entry.duration_seconds = j.value("duration_seconds", std::int64_t {0});
    entry.frames_sent = j.value("frames_sent", std::uint64_t {0});
    entry.packets_sent = j.value("packets_sent", std::uint64_t {0});
    entry.bytes_sent = j.value("bytes_sent", std::uint64_t {0});
    entry.idr_requests = j.value("idr_requests", std::uint64_t {0});
    entry.client_reported_losses = j.value("client_reported_losses", std::uint64_t {0});
    entry.avg_encode_latency_ms = j.value("avg_encode_latency_ms", 0.0);
    entry.peak_encode_latency_ms = j.value("peak_encode_latency_ms", 0.0);
    return entry;
  }

  nlohmann::json to_json(const host_stats_snapshot_t &stats) {
    nlohmann::json j {
      {"status", true},
      {"cpu_percent", stats.cpu_percent},
      {"memory_used_mb", stats.memory_used_mb},
      {"memory_total_mb", stats.memory_total_mb},
      {"memory_percent", stats.memory_percent},
      {"gpu_name", stats.gpu_name},
      {"vram_used_mb", stats.vram_used_mb},
      {"vram_total_mb", stats.vram_total_mb},
      {"timestamp_unix", stats.timestamp_unix},
    };
    if (stats.gpu_percent.has_value()) {
      j["gpu_percent"] = *stats.gpu_percent;
    } else {
      j["gpu_percent"] = nullptr;
    }
    if (stats.gpu_temp_c.has_value()) {
      j["gpu_temp_c"] = *stats.gpu_temp_c;
    } else {
      j["gpu_temp_c"] = nullptr;
    }
    return j;
  }

  session_history_store_t::session_history_store_t(std::filesystem::path storage_path, const std::size_t max_entries):
      storage_path_(std::move(storage_path)),
      max_entries_(std::max<std::size_t>(1, max_entries)) {
  }

  void session_history_store_t::load_unlocked() {
    if (loaded_) {
      return;
    }
    loaded_ = true;
    entries_.clear();

    if (storage_path_.empty()) {
      return;
    }
    std::error_code ec;
    if (!std::filesystem::exists(storage_path_, ec)) {
      return;
    }

    const auto raw = file_handler::read_file(storage_path_.string().c_str());
    if (raw.empty()) {
      return;
    }

    try {
      const auto parsed = nlohmann::json::parse(raw);
      if (!parsed.is_object() || !parsed.contains("sessions") || !parsed["sessions"].is_array()) {
        return;
      }
      for (const auto &item : parsed["sessions"]) {
        if (auto entry = history_entry_from_json(item)) {
          entries_.push_back(std::move(*entry));
          if (entries_.size() >= max_entries_) {
            break;
          }
        }
      }
    } catch (const std::exception &e) {
      BOOST_LOG(warning) << "Failed to parse session history ["sv << storage_path_.string() << "]: "sv << e.what();
      entries_.clear();
    }
  }

  void session_history_store_t::save_unlocked() const {
    if (storage_path_.empty()) {
      return;
    }

    nlohmann::json root;
    root["version"] = 1;
    nlohmann::json arr = nlohmann::json::array();
    for (const auto &entry : entries_) {
      arr.push_back(to_json(entry));
    }
    root["sessions"] = std::move(arr);

    std::error_code ec;
    if (storage_path_.has_parent_path()) {
      std::filesystem::create_directories(storage_path_.parent_path(), ec);
    }

    const auto temp_path = std::filesystem::path {storage_path_.string() + ".tmp"};
    if (file_handler::write_file(temp_path.string().c_str(), root.dump(2)) == 0) {
      std::filesystem::rename(temp_path, storage_path_, ec);
      if (ec) {
        file_handler::write_file(storage_path_.string().c_str(), root.dump(2));
        std::filesystem::remove(temp_path, ec);
      }
    }
  }

  void session_history_store_t::record(session_history_entry_t entry) {
    if (entry.uuid.empty()) {
      return;
    }
    std::lock_guard lg(mutex_);
    load_unlocked();

    std::erase_if(entries_, [&](const session_history_entry_t &existing) {
      return existing.uuid == entry.uuid;
    });
    entries_.insert(entries_.begin(), std::move(entry));
    if (entries_.size() > max_entries_) {
      entries_.resize(max_entries_);
    }
    save_unlocked();
  }

  std::vector<session_history_entry_t> session_history_store_t::list(const std::size_t limit, const std::size_t offset) const {
    std::lock_guard lg(mutex_);
    const_cast<session_history_store_t *>(this)->load_unlocked();

    if (offset >= entries_.size() || limit == 0) {
      return {};
    }
    const auto end = std::min(entries_.size(), offset + limit);
    return {entries_.begin() + static_cast<std::ptrdiff_t>(offset), entries_.begin() + static_cast<std::ptrdiff_t>(end)};
  }

  std::size_t session_history_store_t::size() const {
    std::lock_guard lg(mutex_);
    const_cast<session_history_store_t *>(this)->load_unlocked();
    return entries_.size();
  }

  bool session_history_store_t::remove(const std::string_view uuid) {
    std::lock_guard lg(mutex_);
    load_unlocked();

    const auto erased = std::erase_if(entries_, [&](const session_history_entry_t &entry) {
      return entry.uuid == uuid;
    });
    if (erased > 0) {
      save_unlocked();
      return true;
    }
    return false;
  }

  void session_history_store_t::clear() {
    std::lock_guard lg(mutex_);
    load_unlocked();
    entries_.clear();
    save_unlocked();
  }

  session_history_store_t &global_history() {
    static session_history_store_t store {platf::appdata() / "session_history.json", MAX_HISTORY_ENTRIES};
    return store;
  }

  void record_completed_session(const live_session_info_t &live) {
    if (live.uuid.empty()) {
      return;
    }
    const auto now = unix_now_seconds();
    session_history_entry_t entry;
    entry.uuid = live.uuid;
    entry.client_uuid = live.client_uuid;
    entry.device_name = live.device_name;
    entry.app_name = live.app_name;
    entry.client_ip = live.client_ip;
    entry.codec = live.codec;
    entry.width = live.width;
    entry.height = live.height;
    entry.fps = live.fps;
    entry.encoder_bitrate_kbps = live.encoder_bitrate_kbps;
    entry.audio_channels = live.audio_channels;
    entry.hdr = live.hdr;
    entry.yuv444 = live.yuv444;
    entry.virtual_display = live.virtual_display;
    entry.start_time_unix = live.start_time_unix > 0 ? live.start_time_unix : now;
    entry.end_time_unix = now;
    entry.duration_seconds = std::max<std::int64_t>(0, now - entry.start_time_unix);
    entry.frames_sent = live.frames_sent;
    entry.packets_sent = live.packets_sent;
    entry.bytes_sent = live.bytes_sent;
    entry.idr_requests = live.idr_requests;
    entry.client_reported_losses = live.client_reported_losses;
    entry.avg_encode_latency_ms = live.avg_encode_latency_ms;
    entry.peak_encode_latency_ms = live.peak_encode_latency_ms;
    global_history().record(std::move(entry));
  }

  host_stats_snapshot_t sample_host_stats() {
    static std::mutex cpu_mutex;
    static std::optional<cpu_ticks_t> last_ticks;

    host_stats_snapshot_t stats;
    stats.timestamp_unix = unix_now_seconds();

#ifdef __linux__
    if (const auto curr = read_linux_cpu_ticks()) {
      std::lock_guard lg(cpu_mutex);
      if (last_ticks) {
        stats.cpu_percent = compute_cpu_percent(*last_ticks, *curr);
      }
      last_ticks = *curr;
    }
    read_linux_memory(stats);
    read_linux_gpu(stats);
#elif defined(_WIN32)
    if (const auto curr = read_windows_cpu_ticks()) {
      std::lock_guard lg(cpu_mutex);
      if (last_ticks) {
        stats.cpu_percent = compute_cpu_percent(*last_ticks, *curr);
      }
      last_ticks = *curr;
    }
    read_windows_memory(stats);
    read_windows_gpu(stats);
#elif defined(__APPLE__)
    (void) cpu_mutex;
    (void) last_ticks;
    read_macos_memory(stats);
#endif

    return stats;
  }
}  // namespace session_telemetry
