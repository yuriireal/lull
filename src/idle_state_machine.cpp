// SPDX-License-Identifier: GPL-3.0-or-later

#include "idle_state_machine.hpp"

#include <algorithm>

namespace lull {

void IdleStateMachine::arm() {
  state_ = MonitorState::MonitoringActive;
  idle_remaining_sec_ = 0;
  warning_remaining_sec_ = 0;
  above_threshold_streak_ = 0;
}

void IdleStateMachine::disarm() {
  state_ = MonitorState::Disarmed;
  idle_remaining_sec_ = 0;
  warning_remaining_sec_ = 0;
  above_threshold_streak_ = 0;
}

void IdleStateMachine::cancel_warning() {
  disarm();
}

TickResult IdleStateMachine::trigger_now() {
  const bool was_warning = (state_ == MonitorState::WarningPopup);
  state_ = MonitorState::Triggered;
  idle_remaining_sec_ = 0;
  warning_remaining_sec_ = 0;
  above_threshold_streak_ = 0;
  return TickResult{
      .state = state_,
      .idle_remaining_sec = 0,
      .warning_remaining_sec = 0,
      .entered_warning = false,
      .exited_warning = was_warning,
      .should_trigger_action = true,
  };
}

TickResult IdleStateMachine::tick(double current_network_bytes_per_sec,
                                  const MonitorConfig& config,
                                  double current_disk_bytes_per_sec) {
  const int idle_dur = std::max(1, config.idle_duration_sec);
  const int warn_dur = std::max(1, config.warning_duration_sec);
  const int reset_grace = std::max(1, config.reset_grace_sec);
  const bool net_below =
      current_network_bytes_per_sec < config.threshold_bytes_per_sec;
  const bool disk_below =
      !config.watch_disk ||
      (current_disk_bytes_per_sec < config.disk_threshold_bytes_per_sec);
  const bool below_threshold = net_below && disk_below;

  TickResult res;

  switch (state_) {
    case MonitorState::Disarmed:
      break;

    case MonitorState::Triggered:
      state_ = MonitorState::Disarmed;
      above_threshold_streak_ = 0;
      break;

    case MonitorState::MonitoringActive:
      above_threshold_streak_ = 0;
      if (below_threshold) {
        // Count the current tick as the first second below threshold.
        idle_remaining_sec_ = idle_dur - 1;
        if (idle_remaining_sec_ <= 0) {
          state_ = MonitorState::WarningPopup;
          warning_remaining_sec_ = warn_dur;
          res.entered_warning = true;
        } else {
          state_ = MonitorState::CountingDown;
        }
      }
      break;

    case MonitorState::CountingDown:
      if (!below_threshold) {
        // Pause without resetting until sustained activity meets reset_grace,
        // absorbing short background filesystem/network bursts.
        ++above_threshold_streak_;
        if (above_threshold_streak_ >= reset_grace) {
          state_ = MonitorState::MonitoringActive;
          idle_remaining_sec_ = 0;
          above_threshold_streak_ = 0;
        }
      } else {
        above_threshold_streak_ = 0;
        // Clamp if user lowered idle duration in settings while counting down.
        if (idle_remaining_sec_ > idle_dur) {
          idle_remaining_sec_ = idle_dur;
        }
        --idle_remaining_sec_;
        if (idle_remaining_sec_ <= 0) {
          idle_remaining_sec_ = 0;
          state_ = MonitorState::WarningPopup;
          warning_remaining_sec_ = warn_dur;
          res.entered_warning = true;
        }
      }
      break;

    case MonitorState::WarningPopup:
      if (!below_threshold) {
        ++above_threshold_streak_;
        if (above_threshold_streak_ >= reset_grace) {
          state_ = MonitorState::MonitoringActive;
          warning_remaining_sec_ = 0;
          above_threshold_streak_ = 0;
          res.exited_warning = true;
        }
      } else {
        above_threshold_streak_ = 0;
        if (warning_remaining_sec_ > warn_dur) {
          warning_remaining_sec_ = warn_dur;
        }
        --warning_remaining_sec_;
        if (warning_remaining_sec_ <= 0) {
          warning_remaining_sec_ = 0;
          state_ = MonitorState::Triggered;
          res.exited_warning = true;
          res.should_trigger_action = true;
        }
      }
      break;
  }

  res.state = state_;
  res.idle_remaining_sec = idle_remaining_sec_;
  res.warning_remaining_sec = warning_remaining_sec_;
  return res;
}

}  // namespace lull
