// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "types.hpp"

namespace lull {

/// Threshold and timing parameters evaluated on each 1-second tick.
struct MonitorConfig {
  double threshold_bytes_per_sec = 100.0 * 1024.0;
  bool watch_disk = true;
  double disk_threshold_bytes_per_sec = 5.0 * 1024.0 * 1024.0;
  int idle_duration_sec = 30;
  int warning_duration_sec = 15;
  /// Consecutive seconds of above-threshold activity required before resetting
  /// an active countdown, preventing brief OS flush bursts from restarting it.
  int reset_grace_sec = 3;
};

/// State snapshot and edge-triggered transition flags returned by tick() / trigger_now().
struct TickResult {
  MonitorState state = MonitorState::Disarmed;
  int idle_remaining_sec = 0;
  int warning_remaining_sec = 0;
  bool entered_warning = false;
  bool exited_warning = false;
  bool should_trigger_action = false;
};

/// Pure state machine driving Lull's idle detection lifecycle:
/// Disarmed -> MonitoringActive <-> CountingDown -> WarningPopup -> Triggered.
class IdleStateMachine {
 public:
  /// Enters MonitoringActive and clears any prior countdown or streak state.
  void arm();

  /// Returns to Disarmed and clears all timers.
  void disarm();

  /// Cancels an active warning countdown and disarms monitoring.
  void cancel_warning();

  /// Immediately transitions to Triggered (e.g., user clicked "<Action> Now").
  TickResult trigger_now();

  /// Advances the state machine by one 1-second sample.
  /// Both network and (when @p config.watch_disk is true) disk throughput must
  /// stay below their thresholds to count down toward a power action.
  TickResult tick(double current_network_bytes_per_sec,
                  const MonitorConfig& config,
                  double current_disk_bytes_per_sec = 0.0);

  MonitorState state() const { return state_; }
  int idle_remaining_sec() const { return idle_remaining_sec_; }
  int warning_remaining_sec() const { return warning_remaining_sec_; }

 private:
  MonitorState state_ = MonitorState::Disarmed;
  int idle_remaining_sec_ = 0;
  int warning_remaining_sec_ = 0;
  int above_threshold_streak_ = 0;
};

}  // namespace lull
