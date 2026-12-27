// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "monitor_utils.hpp"
#include "types.hpp"

#include <cstddef>
#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lull {

/// Snapshot of cumulative read/write byte counters for a single block device.
struct DiskCounters {
  std::string name;
  uint64_t read_bytes = 0;
  uint64_t write_bytes = 0;
};

/// Reads Linux /proc/diskstats counters and computes smoothed disk throughput.
/// Filters to whole physical disks in automatic mode so partitions and virtual
/// devices (loop, zram, dm) do not double-count or skew idle detection.
class DiskMonitor {
 public:
  static constexpr std::size_t kMaxSmoothingWindow = 8;
  /// Kernel /proc/diskstats sector counts are always in 512-byte units,
  /// regardless of the drive's physical sector size.
  static constexpr uint64_t kSectorSizeBytes = 512ULL;

  /// @param smoothing_window Sliding median window in samples (default 5s so
  ///        1-2s Btrfs/journald/NVMe flush spikes are rejected completely).
  explicit DiskMonitor(std::size_t smoothing_window = 5);

  DiskMonitor(const DiskMonitor&) = delete;
  DiskMonitor& operator=(const DiskMonitor&) = delete;

  /// Returns true only for whole physical block devices (nvmeXnY, mmcblkX,
  /// sdX, vdX, hdX, xvdX), rejecting partitions and virtual devices.
  static bool is_physical_whole_disk(std::string_view name);

  /// Parses all valid block-device rows from a /proc/diskstats stream.
  static std::vector<DiskCounters> parse_proc_diskstats(std::istream& in);

  /// Zero-allocation parser that aggregates matching block-device byte counters
  /// directly from raw /proc/diskstats text.
  /// @param device_filter Specific device name, or ""/"auto" for all whole
  ///        physical disks.
  static uint64_t parse_and_aggregate_fast(std::string_view content,
                                           DiskDirection direction,
                                           std::string_view device_filter);

  /// Returns a sorted list of detected whole physical disk names.
  static std::vector<std::string> list_disks(
      const std::string& proc_diskstats_path = "/proc/diskstats");

  /// Polls @p proc_diskstats_path and returns smoothed disk I/O in bytes/sec.
  /// @return std::nullopt on the initial baseline call or if reading fails.
  std::optional<double> sample_bytes_per_sec(
      DiskDirection direction,
      std::string_view device_filter,
      double elapsed_seconds = 1.0,
      const std::string& proc_diskstats_path = "/proc/diskstats");

  /// Deterministic sampling overload for unit tests using pre-parsed counters.
  std::optional<double> sample_from_counters(
      const std::vector<DiskCounters>& counters,
      DiskDirection direction,
      std::string_view device_filter,
      double elapsed_seconds = 1.0);

  /// Resets the baseline counter and smoothing history.
  void reset();

 private:
  static uint64_t aggregate_bytes(const std::vector<DiskCounters>& counters,
                                  DiskDirection direction,
                                  std::string_view device_filter);

  detail::RateSmoother<kMaxSmoothingWindow> smoother_;
  detail::ProcFileReader reader_;
};

}  // namespace lull
