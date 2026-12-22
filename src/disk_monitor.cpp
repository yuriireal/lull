// SPDX-License-Identifier: GPL-3.0-or-later

#include "disk_monitor.hpp"

#include <algorithm>
#include <fstream>

namespace lull {

namespace {

bool all_digits(std::string_view sv) {
  if (sv.empty()) return false;
  for (char c : sv) {
    if (c < '0' || c > '9') return false;
  }
  return true;
}

bool all_lower(std::string_view sv) {
  if (sv.empty()) return false;
  for (char c : sv) {
    if (c < 'a' || c > 'z') return false;
  }
  return true;
}

}  // namespace

DiskMonitor::DiskMonitor(std::size_t smoothing_window)
    : smoother_(smoothing_window) {}

bool DiskMonitor::is_physical_whole_disk(std::string_view name) {
  if (name.empty()) return false;

  // NVMe whole namespaces: nvme<digits>n<digits> (excludes partitions nvme0n1p1
  // and multipath controllers nvme0c0n1).
  if (name.starts_with("nvme")) {
    auto rest = name.substr(4);
    auto n_pos = rest.find('n');
    if (n_pos == std::string_view::npos) return false;
    return all_digits(rest.substr(0, n_pos)) &&
           all_digits(rest.substr(n_pos + 1));
  }

  // eMMC / SD cards: mmcblk<digits> (excludes mmcblk0p1, mmcblk0boot0).
  if (name.starts_with("mmcblk")) {
    return all_digits(name.substr(6));
  }

  // SATA / SCSI / USB / VirtIO / Xen / IDE whole disks (excludes sda1, vda2).
  if (name.starts_with("xvd")) return all_lower(name.substr(3));
  if (name.starts_with("sd") || name.starts_with("vd") ||
      name.starts_with("hd")) {
    return all_lower(name.substr(2));
  }

  return false;
}

std::vector<DiskCounters> DiskMonitor::parse_proc_diskstats(std::istream& in) {
  std::vector<DiskCounters> result;
  std::string line;

  while (std::getline(in, line)) {
    std::string_view sv(line);
    uint64_t major = 0, minor = 0, skip = 0;
    uint64_t sectors_read = 0, sectors_written = 0;
    std::string_view name;

    // /proc/diskstats columns (1-based): major (1), minor (2), name (3),
    // reads_completed (4), reads_merged (5), sectors_read (6), ms_reading (7),
    // writes_completed (8), writes_merged (9), sectors_written (10).
    if (detail::read_u64(sv, major) && detail::read_u64(sv, minor) &&
        detail::read_token(sv, name) && detail::read_u64(sv, skip) &&
        detail::read_u64(sv, skip) && detail::read_u64(sv, sectors_read) &&
        detail::read_u64(sv, skip) && detail::read_u64(sv, skip) &&
        detail::read_u64(sv, skip) && detail::read_u64(sv, sectors_written)) {
      result.push_back(DiskCounters{
          std::string(name),
          sectors_read * kSectorSizeBytes,
          sectors_written * kSectorSizeBytes,
      });
    }
  }
  return result;
}

uint64_t DiskMonitor::parse_and_aggregate_fast(
    std::string_view content,
    DiskDirection direction,
    std::string_view device_filter) {
  const bool auto_mode = device_filter.empty() || device_filter == "auto";
  uint64_t total = 0;

  while (!content.empty()) {
    auto nl = content.find('\n');
    std::string_view line =
        (nl == std::string_view::npos) ? content : content.substr(0, nl);
    content = (nl == std::string_view::npos) ? std::string_view{}
                                             : content.substr(nl + 1);

    uint64_t major = 0, minor = 0;
    std::string_view name;
    if (!detail::read_u64(line, major) || !detail::read_u64(line, minor) ||
        !detail::read_token(line, name)) {
      continue;
    }

    if (auto_mode) {
      if (!is_physical_whole_disk(name)) continue;
    } else if (name != device_filter) {
      continue;
    }

    // Skip reads_completed (4) and reads_merged (5) to reach sectors_read (6).
    uint64_t skip = 0, sectors_read = 0, sectors_written = 0;
    if (!detail::read_u64(line, skip) || !detail::read_u64(line, skip) ||
        !detail::read_u64(line, sectors_read)) {
      continue;
    }

    if (direction == DiskDirection::Read) {
      total += sectors_read * kSectorSizeBytes;
      continue;
    }

    // Skip ms_reading (7), writes_completed (8), writes_merged (9) to reach
    // sectors_written (10).
    if (detail::read_u64(line, skip) && detail::read_u64(line, skip) &&
        detail::read_u64(line, skip) && detail::read_u64(line, sectors_written)) {
      uint64_t sectors = (direction == DiskDirection::Write)
                             ? sectors_written
                             : (sectors_read + sectors_written);
      total += sectors * kSectorSizeBytes;
    }
  }
  return total;
}

std::vector<std::string> DiskMonitor::list_disks(
    const std::string& proc_diskstats_path) {
  std::ifstream file(proc_diskstats_path);
  if (!file.is_open()) return {};

  auto counters = parse_proc_diskstats(file);
  std::vector<std::string> names;
  for (const auto& c : counters) {
    if (is_physical_whole_disk(c.name)) names.push_back(c.name);
  }
  std::sort(names.begin(), names.end());
  return names;
}

uint64_t DiskMonitor::aggregate_bytes(
    const std::vector<DiskCounters>& counters,
    DiskDirection direction,
    std::string_view device_filter) {
  const bool auto_mode = device_filter.empty() || device_filter == "auto";
  uint64_t total = 0;

  for (const auto& c : counters) {
    if (auto_mode) {
      if (!is_physical_whole_disk(c.name)) continue;
    } else if (c.name != device_filter) {
      continue;
    }

    switch (direction) {
      case DiskDirection::Both:
        total += c.read_bytes + c.write_bytes;
        break;
      case DiskDirection::Read:
        total += c.read_bytes;
        break;
      case DiskDirection::Write:
        total += c.write_bytes;
        break;
    }
  }
  return total;
}

std::optional<double> DiskMonitor::sample_from_counters(
    const std::vector<DiskCounters>& counters,
    DiskDirection direction,
    std::string_view device_filter,
    double elapsed_seconds) {
  return smoother_.record(aggregate_bytes(counters, direction, device_filter),
                          elapsed_seconds);
}

std::optional<double> DiskMonitor::sample_bytes_per_sec(
    DiskDirection direction,
    std::string_view device_filter,
    double elapsed_seconds,
    const std::string& proc_diskstats_path) {
  auto content = reader_.read(proc_diskstats_path);
  if (!content.has_value()) return std::nullopt;

  uint64_t current =
      parse_and_aggregate_fast(*content, direction, device_filter);
  return smoother_.record(current, elapsed_seconds);
}

void DiskMonitor::reset() {
  smoother_.reset();
}

}  // namespace lull
