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

/// Snapshot of cumulative RX/TX byte counters for a single network interface.
struct InterfaceCounters {
  std::string name;
  uint64_t rx_bytes = 0;
  uint64_t tx_bytes = 0;
};

/// Reads Linux /proc/net/dev counters and computes smoothed network throughput.
/// Works inside Flatpak sandboxes when --share=network is granted.
class NetworkMonitor {
 public:
  static constexpr std::size_t kMaxSmoothingWindow = 8;

  /// @param smoothing_window Moving-average window in samples (default 3s).
  explicit NetworkMonitor(std::size_t smoothing_window = 3);

  NetworkMonitor(const NetworkMonitor&) = delete;
  NetworkMonitor& operator=(const NetworkMonitor&) = delete;

  /// Parses all interface rows from a /proc/net/dev stream.
  static std::vector<InterfaceCounters> parse_proc_net_dev(std::istream& in);

  /// Zero-allocation parser that aggregates matching interface byte counters
  /// directly from raw /proc/net/dev text.
  /// @param interface_filter Specific interface name, or ""/"auto" for all
  ///        non-virtual interfaces.
  static uint64_t parse_and_aggregate_fast(std::string_view content,
                                           TrafficDirection direction,
                                           std::string_view interface_filter);

  /// Returns true for loopback, container, bridge, VPN, and VM interfaces
  /// excluded in automatic interface mode.
  static bool is_virtual_interface(std::string_view name);

  /// Returns a sorted list of detected network interfaces (excluding loopback).
  static std::vector<std::string> list_interfaces(
      const std::string& proc_net_dev_path = "/proc/net/dev");

  /// Polls @p proc_net_dev_path and returns smoothed throughput in bytes/sec.
  /// @return std::nullopt on the initial baseline call or if reading fails.
  std::optional<double> sample_bytes_per_sec(
      TrafficDirection direction,
      std::string_view interface_filter,
      double elapsed_seconds = 1.0,
      const std::string& proc_net_dev_path = "/proc/net/dev");

  /// Deterministic sampling overload for unit tests using pre-parsed counters.
  std::optional<double> sample_from_counters(
      const std::vector<InterfaceCounters>& counters,
      TrafficDirection direction,
      std::string_view interface_filter,
      double elapsed_seconds = 1.0);

  /// Resets the baseline counter and smoothing history.
  void reset();

 private:
  static uint64_t aggregate_bytes(
      const std::vector<InterfaceCounters>& counters,
      TrafficDirection direction,
      std::string_view interface_filter);

  detail::RateSmoother<kMaxSmoothingWindow> smoother_;
  detail::ProcFileReader reader_;
};

}  // namespace lull
