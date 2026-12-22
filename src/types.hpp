// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lull {

/// Power action executed once activity stays below threshold.
/// Enum ordinals match the GtkStringList order in MainWindow's Action combo row.
enum class PowerAction {
  Sleep = 0,
  ShutDown = 1,
  Restart = 2,
};

/// Network traffic direction watched by NetworkMonitor.
/// Enum ordinals match the GtkStringList order in Preferences.
enum class TrafficDirection {
  Download = 0,
  Upload = 1,
  Both = 2,
};

/// Disk I/O direction watched by DiskMonitor.
/// Enum ordinals match the GtkStringList order in Preferences.
enum class DiskDirection {
  Both = 0,
  Read = 1,
  Write = 2,
};

/// Display and input unit for speed thresholds.
/// Enum ordinals match the GtkStringList order in Preferences.
enum class ThresholdUnit {
  KBps = 0,
  MBps = 1,
};

/// Lifecycle states of IdleStateMachine.
enum class MonitorState {
  Disarmed,
  MonitoringActive,
  CountingDown,
  WarningPopup,
  Triggered,
};

/// Availability reported by org.freedesktop.login1.Manager.Can* methods.
enum class PowerCapability {
  Yes,
  Challenge,
  No,
  NotAvailable,
  Error,
};

/// Formats a byte rate using binary (1024-based) IEC units (B/s, KB/s, MB/s, GB/s).
/// Negative inputs are clamped to 0 B/s.
std::string format_speed(double bytes_per_sec);

/// Formats a non-negative duration as "M:SS", or "H:MM:SS" when >= 1 hour.
std::string format_duration(int total_seconds);

/// Converts a threshold value and unit to bytes/sec using 1024-based units so
/// threshold comparisons match format_speed(). Values < 1 are clamped to 1.
double threshold_to_bytes_per_sec(int value, ThresholdUnit unit);

/// Maps a live throughput reading to a normalized [0.0, 1.0] ring fill level
/// anchored at 0.35 when @p speed_bps equals @p threshold_bps.
double activity_ring_level(double speed_bps, double threshold_bps);

/// UI display label (e.g., "Shut Down") for @p action.
std::string_view action_label(PowerAction action);

/// Present-participle label (e.g., "Shutting down") used in countdown headings.
std::string_view action_gerund(PowerAction action);

/// Serializes @p action to its GSettings choice string.
const char* action_to_key(PowerAction action);

/// Parses a GSettings choice string, falling back to PowerAction::Sleep.
PowerAction action_from_key(std::string_view key);

/// Strictly parses a CLI power action ("sleep", "shutdown", "restart").
std::optional<PowerAction> parse_action_strict(std::string_view key);

/// UI display label for @p dir.
std::string_view direction_label(TrafficDirection dir);

/// Serializes @p dir to its GSettings choice string.
const char* direction_to_key(TrafficDirection dir);

/// Parses a GSettings choice string, falling back to TrafficDirection::Download.
TrafficDirection direction_from_key(std::string_view key);

/// UI display label for @p dir.
std::string_view disk_direction_label(DiskDirection dir);

/// Serializes @p dir to its GSettings choice string.
const char* disk_direction_to_key(DiskDirection dir);

/// Parses a GSettings choice string, falling back to DiskDirection::Both.
DiskDirection disk_direction_from_key(std::string_view key);

/// UI display label ("KB/s" or "MB/s") for @p unit.
std::string_view unit_label(ThresholdUnit unit);

/// Serializes @p unit to its GSettings choice string.
const char* unit_to_key(ThresholdUnit unit);

/// Parses a GSettings choice string, falling back to ThresholdUnit::KBps.
ThresholdUnit unit_from_key(std::string_view key);

/// Parses a systemd-logind Can* reply ("yes", "challenge", "no", "na").
PowerCapability capability_from_logind(std::string_view reply);

/// Returns a gettext-marked printf format string ("%s ...") for non-Yes
/// capabilities, or nullptr for PowerCapability::Yes.
const char* capability_warning_format(PowerCapability cap);

/// Returns an empty string for Yes, or a concise warning message otherwise.
std::string capability_warning_message(PowerAction action, PowerCapability cap);

}  // namespace lull
