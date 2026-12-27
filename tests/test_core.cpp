// SPDX-License-Identifier: GPL-3.0-or-later

#include "disk_monitor.hpp"
#include "idle_state_machine.hpp"
#include "monitor_utils.hpp"
#include "network_monitor.hpp"
#include "types.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

bool approx_eq(double a, double b, double eps = 1e-3) {
  return std::fabs(a - b) <= eps;
}

void test_formatting() {
  check(lull::format_speed(0.0) == "0 B/s", "format_speed 0 B/s");
  check(lull::format_speed(512.0) == "512 B/s", "format_speed 512 B/s");
  check(lull::format_speed(1536.0) == "1.5 KB/s", "format_speed 1.5 KB/s");
  check(lull::format_speed(1024.0 * 1024.0 * 12.5) == "12.5 MB/s",
        "format_speed 12.5 MB/s");

  check(lull::format_duration(0) == "0:00", "format_duration 0");
  check(lull::format_duration(42) == "0:42", "format_duration 42");
  check(lull::format_duration(125) == "2:05", "format_duration 125");
  check(lull::format_duration(3661) == "1:01:01", "format_duration 3661");

  check(approx_eq(lull::threshold_to_bytes_per_sec(100, lull::ThresholdUnit::KBps),
                  102400.0),
        "threshold KB/s");
  check(approx_eq(lull::threshold_to_bytes_per_sec(2, lull::ThresholdUnit::MBps),
                  2.0 * 1024.0 * 1024.0),
        "threshold MB/s");

  check(approx_eq(lull::activity_ring_level(0.0, 102400.0), 0.0),
        "ring level 0 at 0 B/s");
  check(approx_eq(lull::activity_ring_level(102400.0, 102400.0), 0.35),
        "ring level 0.35 at threshold");
  check(lull::activity_ring_level(102400.0 * 10.0, 102400.0) > 0.5 &&
            lull::activity_ring_level(102400.0 * 10.0, 102400.0) < 0.7,
        "ring level scales smoothly above threshold");
  check(approx_eq(lull::activity_ring_level(102400.0 * 10000.0, 102400.0), 1.0),
        "ring level clamps at 1.0");

  check(lull::capability_from_logind("yes") == lull::PowerCapability::Yes,
        "capability yes");
  check(lull::capability_from_logind("challenge") ==
            lull::PowerCapability::Challenge,
        "capability challenge");
  check(lull::capability_from_logind("no") == lull::PowerCapability::No,
        "capability no");
  check(lull::capability_from_logind("na") ==
            lull::PowerCapability::NotAvailable,
        "capability na");
  check(lull::capability_from_logind("unexpected") ==
            lull::PowerCapability::Error,
        "capability unknown");

  check(lull::capability_warning_message(lull::PowerAction::Sleep,
                                         lull::PowerCapability::Yes)
            .empty(),
        "capability warning empty for yes");
  check(!lull::capability_warning_message(lull::PowerAction::ShutDown,
                                          lull::PowerCapability::Challenge)
             .empty(),
        "capability warning non-empty for challenge");
  check(!lull::capability_warning_message(lull::PowerAction::Sleep,
                                          lull::PowerCapability::NotAvailable)
             .empty(),
        "capability warning non-empty for na");

  check(lull::parse_action_strict("sleep") == lull::PowerAction::Sleep,
        "parse_action_strict sleep");
  check(lull::parse_action_strict("shutdown") == lull::PowerAction::ShutDown,
        "parse_action_strict shutdown");
  check(lull::parse_action_strict("restart") == lull::PowerAction::Restart,
        "parse_action_strict restart");
  check(!lull::parse_action_strict("hibernate").has_value(),
        "parse_action_strict rejects unknown");
  check(!lull::parse_action_strict("").has_value(),
        "parse_action_strict rejects empty");
}

void test_proc_net_dev_parsing() {
  const std::string fixture =
      "Inter-|   Receive                                                |  Transmit\n"
      " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
      "    lo:  100000     100    0    0    0     0          0         0   100000     100    0    0    0     0       0          0\n"
      "docker0: 500000     200    0    0    0     0          0         0   600000     200    0    0    0     0       0          0\n"
      "br-abc1: 200000     100    0    0    0     0          0         0   300000     100    0    0    0     0       0          0\n"
      "enp9s0: 1000000    1000    0    0    0     0          0         0   250000     500    0    0    0     0       0          0\n";

  std::istringstream in(fixture);
  auto counters = lull::NetworkMonitor::parse_proc_net_dev(in);
  check(counters.size() == 4, "parsed 4 interfaces");
  check(counters[3].name == "enp9s0", "interface name enp9s0");
  check(counters[3].rx_bytes == 1000000, "enp9s0 rx_bytes");
  check(counters[3].tx_bytes == 250000, "enp9s0 tx_bytes");

  check(lull::NetworkMonitor::is_virtual_interface("lo"), "lo is virtual");
  check(lull::NetworkMonitor::is_virtual_interface("docker0"),
        "docker0 is virtual");
  check(lull::NetworkMonitor::is_virtual_interface("br-abc1"),
        "br-abc1 is virtual");
  check(lull::NetworkMonitor::is_virtual_interface("tailscale0"),
        "tailscale0 is virtual");
  check(lull::NetworkMonitor::is_virtual_interface("zt123456"),
        "zt123456 is virtual");
  check(lull::NetworkMonitor::is_virtual_interface("waydroid0"),
        "waydroid0 is virtual");
  check(lull::NetworkMonitor::is_virtual_interface("incusbr0"),
        "incusbr0 is virtual");
  check(lull::NetworkMonitor::is_virtual_interface("lxdbr0"),
        "lxdbr0 is virtual");
  check(!lull::NetworkMonitor::is_virtual_interface("enp9s0"),
        "enp9s0 is physical");
  check(!lull::NetworkMonitor::is_virtual_interface("wlan0"),
        "wlan0 is physical");

  // Fast zero-allocation parser must match the istream parser for all modes.
  check(lull::NetworkMonitor::parse_and_aggregate_fast(
            fixture, lull::TrafficDirection::Download, "auto") == 1000000,
        "fast parser auto download");
  check(lull::NetworkMonitor::parse_and_aggregate_fast(
            fixture, lull::TrafficDirection::Upload, "auto") == 250000,
        "fast parser auto upload");
  check(lull::NetworkMonitor::parse_and_aggregate_fast(
            fixture, lull::TrafficDirection::Both, "auto") == 1250000,
        "fast parser auto both");
  check(lull::NetworkMonitor::parse_and_aggregate_fast(
            fixture, lull::TrafficDirection::Upload, "docker0") == 600000,
        "fast parser explicit docker0 upload");
}

void test_network_monitor_sampling() {
  lull::NetworkMonitor mon(3);

  std::vector<lull::InterfaceCounters> t0 = {
      {"lo", 1000, 1000},
      {"docker0", 5000, 5000},
      {"enp9s0", 10000, 2000},
  };
  std::vector<lull::InterfaceCounters> t1 = {
      {"lo", 99999, 99999},
      {"docker0", 88888, 88888},
      {"enp9s0", 11000, 2500},
  };
  std::vector<lull::InterfaceCounters> t2 = {
      {"lo", 99999, 99999},
      {"docker0", 88888, 88888},
      {"enp9s0", 14000, 3500},
  };

  // Baseline sample returns nullopt
  auto r0 = mon.sample_from_counters(t0, lull::TrafficDirection::Download, "auto", 1.0);
  check(!r0.has_value(), "first sample is baseline nullopt");

  // Auto mode ignores lo & docker0; enp9s0 delta RX = 1000 B/s
  auto r1 = mon.sample_from_counters(t1, lull::TrafficDirection::Download, "auto", 1.0);
  check(r1.has_value() && approx_eq(*r1, 1000.0), "second sample is 1000 B/s");

  // Next delta RX = 3000 B/s -> moving average of (1000, 3000) = 2000 B/s
  auto r2 = mon.sample_from_counters(t2, lull::TrafficDirection::Download, "auto", 1.0);
  check(r2.has_value() && approx_eq(*r2, 2000.0), "smoothed sample is 2000 B/s");

  // Wrap-around test for 3-sample fixed ring buffer:
  // t3 delta = 5000 -> avg(1000, 3000, 5000) = 3000
  // t4 delta = 7000 -> avg(3000, 5000, 7000) = 5000
  std::vector<lull::InterfaceCounters> t3 = {{"enp9s0", 19000, 3500}};
  std::vector<lull::InterfaceCounters> t4 = {{"enp9s0", 26000, 3500}};
  auto r3 = mon.sample_from_counters(t3, lull::TrafficDirection::Download, "auto", 1.0);
  check(r3.has_value() && approx_eq(*r3, 3000.0), "ring buffer 3rd sample = 3000");
  auto r4 = mon.sample_from_counters(t4, lull::TrafficDirection::Download, "auto", 1.0);
  check(r4.has_value() && approx_eq(*r4, 5000.0), "ring buffer wrap-around = 5000");

  // Specific interface (docker0) Upload mode
  mon.reset();
  check(!mon.sample_from_counters(t0, lull::TrafficDirection::Upload, "docker0", 1.0)
             .has_value(),
        "reset baseline");
  auto r_docker =
      mon.sample_from_counters(t1, lull::TrafficDirection::Upload, "docker0", 1.0);
  check(r_docker.has_value() && approx_eq(*r_docker, 83888.0),
        "explicit virtual interface upload delta");

  // Both direction on enp9s0
  mon.reset();
  mon.sample_from_counters(t0, lull::TrafficDirection::Both, "enp9s0", 1.0);
  auto r_both =
      mon.sample_from_counters(t1, lull::TrafficDirection::Both, "enp9s0", 1.0);
  check(r_both.has_value() && approx_eq(*r_both, 1500.0),
        "both direction delta = rx(1000) + tx(500)");
}

void test_idle_state_machine() {
  lull::IdleStateMachine sm;
  lull::MonitorConfig cfg{
      .threshold_bytes_per_sec = 1000.0,
      .idle_duration_sec = 3,
      .warning_duration_sec = 2,
      .reset_grace_sec = 1,
  };

  // Disarmed ignores ticks
  auto r = sm.tick(0.0, cfg);
  check(r.state == lull::MonitorState::Disarmed, "stays disarmed");

  sm.arm();
  check(sm.state() == lull::MonitorState::MonitoringActive, "armed active");

  // Above threshold stays active
  r = sm.tick(2000.0, cfg);
  check(r.state == lull::MonitorState::MonitoringActive, "above threshold active");

  // Below threshold starts countdown (3 -> 2 -> 1 -> WarningPopup)
  r = sm.tick(500.0, cfg);
  check(r.state == lull::MonitorState::CountingDown && r.idle_remaining_sec == 2,
        "countdown tick 1 (2s left)");

  // Traffic spike resets countdown
  r = sm.tick(1500.0, cfg);
  check(r.state == lull::MonitorState::MonitoringActive,
        "spike resets to active");

  // Drop below threshold all the way to WarningPopup
  r = sm.tick(100.0, cfg);
  check(r.state == lull::MonitorState::CountingDown && r.idle_remaining_sec == 2,
        "countdown restart 2s");
  r = sm.tick(100.0, cfg);
  check(r.state == lull::MonitorState::CountingDown && r.idle_remaining_sec == 1,
        "countdown 1s");
  r = sm.tick(100.0, cfg);
  check(r.state == lull::MonitorState::WarningPopup && r.entered_warning &&
            r.warning_remaining_sec == 2,
        "entered warning popup with 2s");

  // Spike during warning popup exits warning and returns to MonitoringActive
  r = sm.tick(5000.0, cfg);
  check(r.state == lull::MonitorState::MonitoringActive && r.exited_warning &&
            !r.should_trigger_action,
        "spike exits warning popup");

  // Enter warning popup again and let it expire -> Triggered
  sm.tick(0.0, cfg);
  sm.tick(0.0, cfg);
  r = sm.tick(0.0, cfg);
  check(r.entered_warning, "re-entered warning");

  r = sm.tick(0.0, cfg);
  check(r.state == lull::MonitorState::WarningPopup &&
            r.warning_remaining_sec == 1,
        "warning 1s left");
  r = sm.tick(0.0, cfg);
  check(r.state == lull::MonitorState::Triggered && r.should_trigger_action &&
            r.exited_warning,
        "warning expired -> triggered");

  // Cancel warning disarms
  sm.arm();
  sm.tick(0.0, cfg);
  sm.tick(0.0, cfg);
  sm.tick(0.0, cfg);
  sm.cancel_warning();
  check(sm.state() == lull::MonitorState::Disarmed, "cancel_warning disarms");
}

void test_disk_monitor() {
  check(lull::DiskMonitor::is_physical_whole_disk("nvme0n1"),
        "nvme0n1 is whole disk");
  check(lull::DiskMonitor::is_physical_whole_disk("nvme1n2"),
        "nvme1n2 is whole disk");
  check(!lull::DiskMonitor::is_physical_whole_disk("nvme0n1p1"),
        "nvme0n1p1 is partition");
  check(!lull::DiskMonitor::is_physical_whole_disk("nvme0c0n1"),
        "nvme0c0n1 is controller");
  check(lull::DiskMonitor::is_physical_whole_disk("sda"), "sda is whole disk");
  check(lull::DiskMonitor::is_physical_whole_disk("vdb"), "vdb is whole disk");
  check(!lull::DiskMonitor::is_physical_whole_disk("sda1"),
        "sda1 is partition");
  check(lull::DiskMonitor::is_physical_whole_disk("mmcblk0"),
        "mmcblk0 is whole disk");
  check(!lull::DiskMonitor::is_physical_whole_disk("mmcblk0p1"),
        "mmcblk0p1 is partition");
  check(!lull::DiskMonitor::is_physical_whole_disk("zram0"),
        "zram0 is virtual");
  check(!lull::DiskMonitor::is_physical_whole_disk("loop0"),
        "loop0 is virtual");
  check(!lull::DiskMonitor::is_physical_whole_disk("dm-0"), "dm-0 is virtual");

  const std::string fixture =
      " 259       0 nvme0n1 100 0 2000 10 50 0 4000 20 0 0 0 0 0 0 0\n"
      " 259       1 nvme0n1p1 100 0 2000 10 50 0 4000 20 0 0 0 0 0 0 0\n"
      " 259       2 nvme1n1 10 0 1000 5 10 0 500 5 0 0 0 0 0 0 0\n"
      " 251       0 zram0 99 0 99999 0 99 0 99999 0 0 0 0 0 0 0 0\n"
      "   7       0 loop0 99 0 88888 0 0 0 0 0 0 0 0 0 0 0 0\n";

  // Auto mode sums nvme0n1 + nvme1n1 only (no nvme0n1p1 double-count, no zram/loop).
  // Read sectors = 2000 + 1000 = 3000 -> * 512 = 1536000 bytes
  // Write sectors = 4000 + 500 = 4500 -> * 512 = 2304000 bytes
  check(lull::DiskMonitor::parse_and_aggregate_fast(
            fixture, lull::DiskDirection::Read, "auto") == 3000ULL * 512ULL,
        "disk fast parser auto read");
  check(lull::DiskMonitor::parse_and_aggregate_fast(
            fixture, lull::DiskDirection::Write, "auto") == 4500ULL * 512ULL,
        "disk fast parser auto write");
  check(lull::DiskMonitor::parse_and_aggregate_fast(
            fixture, lull::DiskDirection::Both, "auto") == 7500ULL * 512ULL,
        "disk fast parser auto both");
  check(lull::DiskMonitor::parse_and_aggregate_fast(
            fixture, lull::DiskDirection::Write, "nvme1n1") == 500ULL * 512ULL,
        "disk fast parser specific device");

  // Ring-buffer sampling
  lull::DiskMonitor dm(3);
  std::vector<lull::DiskCounters> d0 = {{"nvme0n1", 1000, 2000},
                                        {"nvme0n1p1", 1000, 2000}};
  std::vector<lull::DiskCounters> d1 = {{"nvme0n1", 3000, 5000},
                                        {"nvme0n1p1", 99999, 99999}};
  std::vector<lull::DiskCounters> d2 = {{"nvme0n1", 5000, 11000},
                                        {"nvme0n1p1", 99999, 99999}};
  check(!dm.sample_from_counters(d0, lull::DiskDirection::Both, "auto", 1.0)
             .has_value(),
        "disk baseline nullopt");
  auto s1 = dm.sample_from_counters(d1, lull::DiskDirection::Both, "auto", 1.0);
  check(s1.has_value() && approx_eq(*s1, 5000.0),
        "disk sample 1: rx delta 2000 + tx delta 3000 = 5000");
  auto s2 = dm.sample_from_counters(d2, lull::DiskDirection::Both, "auto", 1.0);
  check(s2.has_value() && approx_eq(*s2, 6500.0),
        "disk sample 2 median(5000, 8000) = 6500");

  // 5-second median filter rejects 1-2s NVMe flush spikes completely while
  // tracking sustained disk activity accurately.
  lull::DiskMonitor median_dm(5);
  uint64_t bytes = 1'000'000;
  median_dm.sample_from_counters({{"nvme0n1", bytes, 0}},
                                 lull::DiskDirection::Read, "auto", 1.0);
  // Fill 4 idle ticks (0 B/s)
  for (int i = 0; i < 4; ++i) {
    auto r = median_dm.sample_from_counters({{"nvme0n1", bytes, 0}},
                                            lull::DiskDirection::Read, "auto",
                                            1.0);
    check(r.has_value() && approx_eq(*r, 0.0), "idle disk stays 0 B/s");
  }
  // 1-second 500 MB NVMe flush burst -> window [0, 0, 0, 0, 500M] -> median 0!
  bytes += 500'000'000ULL;
  auto spike1 = median_dm.sample_from_counters({{"nvme0n1", bytes, 0}},
                                               lull::DiskDirection::Read,
                                               "auto", 1.0);
  check(spike1.has_value() && approx_eq(*spike1, 0.0),
        "1s 500 MB/s disk spike is rejected by 5s median");

  // 2nd consecutive 500 MB spike -> window [0, 0, 0, 500M, 500M] -> median 0!
  bytes += 500'000'000ULL;
  auto spike2 = median_dm.sample_from_counters({{"nvme0n1", bytes, 0}},
                                               lull::DiskDirection::Read,
                                               "auto", 1.0);
  check(spike2.has_value() && approx_eq(*spike2, 0.0),
        "2s 500 MB/s disk spike is rejected by 5s median");

  // 3rd consecutive sustained active tick (50 MB/s) -> window [0, 0, 500M, 500M, 50M]
  // -> sorted [0, 0, 50M, 500M, 500M] -> median = 50 MB/s!
  bytes += 50'000'000ULL;
  auto sustained = median_dm.sample_from_counters({{"nvme0n1", bytes, 0}},
                                                  lull::DiskDirection::Read,
                                                  "auto", 1.0);
  check(sustained.has_value() && approx_eq(*sustained, 50'000'000.0),
        "3s sustained disk activity is reported by 5s median");
}

void test_combined_network_and_disk_state_machine() {
  lull::IdleStateMachine sm;
  lull::MonitorConfig cfg{
      .threshold_bytes_per_sec = 1000.0,
      .watch_disk = true,
      .disk_threshold_bytes_per_sec = 5000.0,
      .idle_duration_sec = 3,
      .warning_duration_sec = 2,
      .reset_grace_sec = 3,
  };

  sm.arm();

  // Network idle (0), but Disk active (10000 >= 5000) -> must stay MonitoringActive!
  auto r = sm.tick(0.0, cfg, 10000.0);
  check(r.state == lull::MonitorState::MonitoringActive,
        "disk active keeps monitoring active");

  // Network active (2000), Disk idle (0) -> must stay MonitoringActive!
  r = sm.tick(2000.0, cfg, 0.0);
  check(r.state == lull::MonitorState::MonitoringActive,
        "network active keeps monitoring active");

  // Both below threshold -> CountingDown (2s left)
  r = sm.tick(100.0, cfg, 500.0);
  check(r.state == lull::MonitorState::CountingDown && r.idle_remaining_sec == 2,
        "both below starts countdown");

  // Brief 2-second disk flush burst must NOT reset the countdown!
  r = sm.tick(100.0, cfg, 8000.0);
  check(r.state == lull::MonitorState::CountingDown && r.idle_remaining_sec == 2,
        "1s burst does not reset countdown");
  r = sm.tick(100.0, cfg, 8000.0);
  check(r.state == lull::MonitorState::CountingDown && r.idle_remaining_sec == 2,
        "2s burst does not reset countdown");

  // Drops back below -> countdown resumes cleanly
  r = sm.tick(100.0, cfg, 200.0);
  check(r.state == lull::MonitorState::CountingDown && r.idle_remaining_sec == 1,
        "countdown resumes after brief burst");

  // 3 consecutive seconds of sustained disk activity DOES reset to MonitoringActive
  sm.tick(100.0, cfg, 8000.0);
  sm.tick(100.0, cfg, 8000.0);
  r = sm.tick(100.0, cfg, 8000.0);
  check(r.state == lull::MonitorState::MonitoringActive,
        "3s sustained disk activity resets countdown");

  // Both below until WarningPopup (3 ticks)
  sm.tick(0.0, cfg, 0.0);
  sm.tick(0.0, cfg, 0.0);
  r = sm.tick(0.0, cfg, 0.0);
  check(r.state == lull::MonitorState::WarningPopup && r.entered_warning,
        "both below enters warning popup");

  // 3s sustained disk spike during WarningPopup exits warning
  sm.tick(0.0, cfg, 9000.0);
  sm.tick(0.0, cfg, 9000.0);
  r = sm.tick(0.0, cfg, 9000.0);
  check(r.state == lull::MonitorState::MonitoringActive && r.exited_warning,
        "3s sustained disk activity exits warning popup");

  // Disabling watch_disk ignores high disk speed
  cfg.watch_disk = false;
  r = sm.tick(0.0, cfg, 999999.0);
  check(r.state == lull::MonitorState::CountingDown,
        "watch_disk=false ignores disk activity");
}

void test_monitor_utils() {
  std::string_view sv = "10 20 30 40 50";
  uint64_t val = 0;
  check(lull::detail::skip_u64(sv, 3) && lull::detail::read_u64(sv, val) &&
            val == 40,
        "skip_u64 advances past N integers");
  check(!lull::detail::skip_u64(sv, 5), "skip_u64 fails if too few tokens");

  // Verify ProcFileReader dynamically grows past its initial 8 KB buffer.
  const std::filesystem::path tmp =
      std::filesystem::temp_directory_path() / "lull_test_large_proc.txt";
  const std::string payload(12000, 'A');
  {
    std::ofstream out(tmp);
    out << payload;
  }
  lull::detail::ProcFileReader reader;
  auto content = reader.read(tmp.string());
  std::filesystem::remove(tmp);
  check(content.has_value() && content->size() == payload.size(),
        "ProcFileReader grows past 8 KB without truncating");
}

}  // namespace

int main() {
  test_formatting();
  test_proc_net_dev_parsing();
  test_network_monitor_sampling();
  test_idle_state_machine();
  test_disk_monitor();
  test_combined_network_and_disk_state_machine();
  test_monitor_utils();

  if (g_failures > 0) {
    std::cerr << g_failures << " test(s) failed.\n";
    return EXIT_FAILURE;
  }
  std::cout << "All core unit tests passed.\n";
  return EXIT_SUCCESS;
}
