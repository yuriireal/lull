// SPDX-License-Identifier: GPL-3.0-or-later

#include "network_monitor.hpp"

#include <algorithm>
#include <fstream>

namespace lull {

NetworkMonitor::NetworkMonitor(std::size_t smoothing_window)
    : smoother_(smoothing_window) {}

std::vector<InterfaceCounters> NetworkMonitor::parse_proc_net_dev(
    std::istream& in) {
  std::vector<InterfaceCounters> result;
  std::string line;

  // Skip the two header lines of /proc/net/dev.
  std::getline(in, line);
  std::getline(in, line);

  while (std::getline(in, line)) {
    auto colon = line.find(':');
    if (colon == std::string::npos) continue;

    std::string_view iface =
        detail::trim_sv(std::string_view(line).substr(0, colon));
    if (iface.empty()) continue;

    std::string_view rest = std::string_view(line).substr(colon + 1);
    uint64_t rx_bytes = 0, skip = 0, tx_bytes = 0;

    // /proc/net/dev column order after ':': rx_bytes (1), 7 rx metadata fields,
    // then tx_bytes (9).
    if (detail::read_u64(rest, rx_bytes) && detail::read_u64(rest, skip) &&
        detail::read_u64(rest, skip) && detail::read_u64(rest, skip) &&
        detail::read_u64(rest, skip) && detail::read_u64(rest, skip) &&
        detail::read_u64(rest, skip) && detail::read_u64(rest, skip) &&
        detail::read_u64(rest, tx_bytes)) {
      result.push_back(
          InterfaceCounters{std::string(iface), rx_bytes, tx_bytes});
    }
  }
  return result;
}

uint64_t NetworkMonitor::parse_and_aggregate_fast(
    std::string_view content,
    TrafficDirection direction,
    std::string_view interface_filter) {
  const bool auto_mode = interface_filter.empty() || interface_filter == "auto";
  uint64_t total = 0;

  // Skip the two banner header lines at the top of /proc/net/dev.
  for (int header = 0; header < 2; ++header) {
    auto nl = content.find('\n');
    if (nl == std::string_view::npos) return 0;
    content.remove_prefix(nl + 1);
  }

  while (!content.empty()) {
    auto nl = content.find('\n');
    std::string_view line =
        (nl == std::string_view::npos) ? content : content.substr(0, nl);
    content = (nl == std::string_view::npos) ? std::string_view{}
                                             : content.substr(nl + 1);

    auto colon = line.find(':');
    if (colon == std::string_view::npos) continue;

    std::string_view iface = detail::trim_sv(line.substr(0, colon));
    if (iface.empty()) continue;

    if (auto_mode) {
      if (is_virtual_interface(iface)) continue;
    } else if (iface != interface_filter) {
      continue;
    }

    std::string_view rest = line.substr(colon + 1);
    uint64_t rx_bytes = 0;
    if (!detail::read_u64(rest, rx_bytes)) continue;

    if (direction == TrafficDirection::Download) {
      total += rx_bytes;
      continue;
    }

    // Skip the 7 remaining RX columns to reach tx_bytes (column 9).
    uint64_t skip = 0, tx_bytes = 0;
    if (detail::read_u64(rest, skip) && detail::read_u64(rest, skip) &&
        detail::read_u64(rest, skip) && detail::read_u64(rest, skip) &&
        detail::read_u64(rest, skip) && detail::read_u64(rest, skip) &&
        detail::read_u64(rest, skip) && detail::read_u64(rest, tx_bytes)) {
      total += (direction == TrafficDirection::Upload) ? tx_bytes
                                                       : (rx_bytes + tx_bytes);
    }
  }
  return total;
}

bool NetworkMonitor::is_virtual_interface(std::string_view name) {
  if (name == "lo") return true;
  constexpr std::string_view kVirtualPrefixes[] = {
      "docker", "br-", "veth", "virbr", "tun", "tap", "wg", "podman", "cni",
      "flannel", "cali", "vboxnet", "vmnet",
  };
  for (auto prefix : kVirtualPrefixes) {
    if (name.starts_with(prefix)) return true;
  }
  return false;
}

std::vector<std::string> NetworkMonitor::list_interfaces(
    const std::string& proc_net_dev_path) {
  std::ifstream file(proc_net_dev_path);
  if (!file.is_open()) return {};

  auto counters = parse_proc_net_dev(file);
  std::vector<std::string> names;
  names.reserve(counters.size());
  for (const auto& c : counters) {
    if (c.name != "lo") names.push_back(c.name);
  }
  std::sort(names.begin(), names.end());
  return names;
}

uint64_t NetworkMonitor::aggregate_bytes(
    const std::vector<InterfaceCounters>& counters,
    TrafficDirection direction,
    std::string_view interface_filter) {
  const bool auto_mode = interface_filter.empty() || interface_filter == "auto";
  uint64_t total = 0;

  for (const auto& c : counters) {
    if (auto_mode) {
      if (is_virtual_interface(c.name)) continue;
    } else if (c.name != interface_filter) {
      continue;
    }

    switch (direction) {
      case TrafficDirection::Download:
        total += c.rx_bytes;
        break;
      case TrafficDirection::Upload:
        total += c.tx_bytes;
        break;
      case TrafficDirection::Both:
        total += c.rx_bytes + c.tx_bytes;
        break;
    }
  }
  return total;
}

std::optional<double> NetworkMonitor::sample_from_counters(
    const std::vector<InterfaceCounters>& counters,
    TrafficDirection direction,
    std::string_view interface_filter,
    double elapsed_seconds) {
  return smoother_.record(
      aggregate_bytes(counters, direction, interface_filter), elapsed_seconds);
}

std::optional<double> NetworkMonitor::sample_bytes_per_sec(
    TrafficDirection direction,
    std::string_view interface_filter,
    double elapsed_seconds,
    const std::string& proc_net_dev_path) {
  auto content = reader_.read(proc_net_dev_path);
  if (!content.has_value()) return std::nullopt;

  uint64_t current =
      parse_and_aggregate_fast(*content, direction, interface_filter);
  return smoother_.record(current, elapsed_seconds);
}

void NetworkMonitor::reset() {
  smoother_.reset();
}

}  // namespace lull
