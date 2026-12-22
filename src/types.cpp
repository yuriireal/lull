// SPDX-License-Identifier: GPL-3.0-or-later

#include "types.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

// Mark static UI strings for xgettext extraction without pulling GLib into lull_core.
#ifndef N_
#define N_(s) (s)
#endif

namespace lull {

std::string format_speed(double bytes_per_sec) {
  if (bytes_per_sec < 0.0) {
    bytes_per_sec = 0.0;
  }

  // Use 1024-based units consistently with threshold_to_bytes_per_sec() so a
  // displayed "100.0 KB/s" matches a 100 KB/s threshold.
  char buf[64];
  constexpr double kKB = 1024.0;
  constexpr double kMB = 1024.0 * 1024.0;
  constexpr double kGB = 1024.0 * 1024.0 * 1024.0;

  if (bytes_per_sec >= kGB) {
    std::snprintf(buf, sizeof(buf), "%.2f GB/s", bytes_per_sec / kGB);
  } else if (bytes_per_sec >= kMB) {
    double mb = bytes_per_sec / kMB;
    std::snprintf(buf, sizeof(buf), mb >= 100.0 ? "%.0f MB/s" : "%.1f MB/s", mb);
  } else if (bytes_per_sec >= kKB) {
    double kb = bytes_per_sec / kKB;
    std::snprintf(buf, sizeof(buf), kb >= 100.0 ? "%.0f KB/s" : "%.1f KB/s", kb);
  } else {
    std::snprintf(buf, sizeof(buf), "%.0f B/s", bytes_per_sec);
  }
  return std::string(buf);
}

std::string format_duration(int total_seconds) {
  total_seconds = std::max(0, total_seconds);
  int hours = total_seconds / 3600;
  int minutes = (total_seconds % 3600) / 60;
  int seconds = total_seconds % 60;

  char buf[32];
  if (hours > 0) {
    std::snprintf(buf, sizeof(buf), "%d:%02d:%02d", hours, minutes, seconds);
  } else {
    std::snprintf(buf, sizeof(buf), "%d:%02d", minutes, seconds);
  }
  return std::string(buf);
}

double threshold_to_bytes_per_sec(int value, ThresholdUnit unit) {
  double clamped = static_cast<double>(std::max(1, value));
  switch (unit) {
    case ThresholdUnit::KBps:
      return clamped * 1024.0;
    case ThresholdUnit::MBps:
      return clamped * 1024.0 * 1024.0;
  }
  return clamped * 1024.0;
}

double activity_ring_level(double speed_bps, double threshold_bps) {
  if (speed_bps <= 0.0) {
    return 0.0;
  }
  const double safe_threshold = std::max(1.0, threshold_bps);
  const double ratio = speed_bps / safe_threshold;
  constexpr double kThresholdAnchor = 0.35;
  if (ratio < 1.0) {
    return kThresholdAnchor * std::sqrt(ratio);
  }
  // Smoothly scale up to 1000x the threshold (e.g. 100 KB/s -> 100 MB/s).
  const double log_frac = std::min(1.0, std::log10(ratio) / 3.0);
  return std::clamp(kThresholdAnchor + (1.0 - kThresholdAnchor) * log_frac, 0.0,
                    1.0);
}

std::string_view action_label(PowerAction action) {
  switch (action) {
    case PowerAction::Sleep:
      return N_("Sleep");
    case PowerAction::ShutDown:
      return N_("Shut Down");
    case PowerAction::Restart:
      return N_("Restart");
  }
  return N_("Sleep");
}

std::string_view action_gerund(PowerAction action) {
  switch (action) {
    case PowerAction::Sleep:
      return N_("Sleeping");
    case PowerAction::ShutDown:
      return N_("Shutting down");
    case PowerAction::Restart:
      return N_("Restarting");
  }
  return N_("Sleeping");
}

const char* action_to_key(PowerAction action) {
  switch (action) {
    case PowerAction::Sleep:
      return "sleep";
    case PowerAction::ShutDown:
      return "shutdown";
    case PowerAction::Restart:
      return "restart";
  }
  return "sleep";
}

PowerAction action_from_key(std::string_view key) {
  if (key == "shutdown") return PowerAction::ShutDown;
  if (key == "restart") return PowerAction::Restart;
  return PowerAction::Sleep;
}

std::optional<PowerAction> parse_action_strict(std::string_view key) {
  if (key == "sleep") return PowerAction::Sleep;
  if (key == "shutdown") return PowerAction::ShutDown;
  if (key == "restart") return PowerAction::Restart;
  return std::nullopt;
}

std::string_view direction_label(TrafficDirection dir) {
  switch (dir) {
    case TrafficDirection::Download:
      return N_("Download");
    case TrafficDirection::Upload:
      return N_("Upload");
    case TrafficDirection::Both:
      return N_("Download & Upload");
  }
  return N_("Download");
}

const char* direction_to_key(TrafficDirection dir) {
  switch (dir) {
    case TrafficDirection::Download:
      return "download";
    case TrafficDirection::Upload:
      return "upload";
    case TrafficDirection::Both:
      return "both";
  }
  return "download";
}

TrafficDirection direction_from_key(std::string_view key) {
  if (key == "upload") return TrafficDirection::Upload;
  if (key == "both") return TrafficDirection::Both;
  return TrafficDirection::Download;
}

std::string_view disk_direction_label(DiskDirection dir) {
  switch (dir) {
    case DiskDirection::Both:
      return N_("Read & Write");
    case DiskDirection::Read:
      return N_("Read");
    case DiskDirection::Write:
      return N_("Write");
  }
  return N_("Read & Write");
}

const char* disk_direction_to_key(DiskDirection dir) {
  switch (dir) {
    case DiskDirection::Both:
      return "both";
    case DiskDirection::Read:
      return "read";
    case DiskDirection::Write:
      return "write";
  }
  return "both";
}

DiskDirection disk_direction_from_key(std::string_view key) {
  if (key == "read") return DiskDirection::Read;
  if (key == "write") return DiskDirection::Write;
  return DiskDirection::Both;
}

std::string_view unit_label(ThresholdUnit unit) {
  switch (unit) {
    case ThresholdUnit::KBps:
      return "KB/s";
    case ThresholdUnit::MBps:
      return "MB/s";
  }
  return "KB/s";
}

const char* unit_to_key(ThresholdUnit unit) {
  switch (unit) {
    case ThresholdUnit::KBps:
      return "kbps";
    case ThresholdUnit::MBps:
      return "mbps";
  }
  return "kbps";
}

ThresholdUnit unit_from_key(std::string_view key) {
  if (key == "mbps") return ThresholdUnit::MBps;
  return ThresholdUnit::KBps;
}

PowerCapability capability_from_logind(std::string_view reply) {
  if (reply == "yes") return PowerCapability::Yes;
  if (reply == "challenge") return PowerCapability::Challenge;
  if (reply == "no") return PowerCapability::No;
  if (reply == "na") return PowerCapability::NotAvailable;
  return PowerCapability::Error;
}

const char* capability_warning_format(PowerCapability cap) {
  switch (cap) {
    case PowerCapability::Yes:
      return nullptr;
    case PowerCapability::Challenge:
      return N_("%s may require authentication while unattended");
    case PowerCapability::No:
      return N_("%s is blocked by system policy or an active inhibitor");
    case PowerCapability::NotAvailable:
      return N_("%s is not supported on this system");
    case PowerCapability::Error:
      return N_("Unable to verify %s availability");
  }
  return nullptr;
}

std::string capability_warning_message(PowerAction action,
                                       PowerCapability cap) {
  const char* fmt = capability_warning_format(cap);
  if (fmt == nullptr) {
    return "";
  }
  char buf[160];
  std::snprintf(buf, sizeof(buf), fmt, action_label(action).data());
  return std::string(buf);
}

}  // namespace lull
