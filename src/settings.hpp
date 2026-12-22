// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "types.hpp"

#include <gio/gio.h>

#include <functional>
#include <string>
#include <vector>

namespace lull {

/// Typed wrapper around GSettings for Lull's schema (io.github.yuriireal.Lull).
/// Falls back to a locally compiled gschemas.compiled next to the executable so
/// uninstalled development builds run without setting GSETTINGS_SCHEMA_DIR.
class Settings {
 public:
  static constexpr const char* kSchemaId = "io.github.yuriireal.Lull";

  Settings();
  ~Settings();

  Settings(const Settings&) = delete;
  Settings& operator=(const Settings&) = delete;

  PowerAction power_action() const;
  void set_power_action(PowerAction action);

  TrafficDirection traffic_direction() const;
  void set_traffic_direction(TrafficDirection dir);

  std::string network_interface() const;
  void set_network_interface(const std::string& iface);

  int threshold_value() const;
  void set_threshold_value(int value);

  ThresholdUnit threshold_unit() const;
  void set_threshold_unit(ThresholdUnit unit);

  /// Network speed threshold converted to bytes/sec.
  double threshold_bytes_per_sec() const;

  bool watch_disk() const;
  void set_watch_disk(bool enabled);

  DiskDirection disk_direction() const;
  void set_disk_direction(DiskDirection dir);

  std::string disk_device() const;
  void set_disk_device(const std::string& device);

  int disk_threshold_value() const;
  void set_disk_threshold_value(int value);

  ThresholdUnit disk_threshold_unit() const;
  void set_disk_threshold_unit(ThresholdUnit unit);

  /// Disk speed threshold converted to bytes/sec.
  double disk_threshold_bytes_per_sec() const;

  int idle_duration_sec() const;
  void set_idle_duration_sec(int seconds);

  int warning_duration_sec() const;
  void set_warning_duration_sec(int seconds);

  bool prevent_sleep() const;
  void set_prevent_sleep(bool enabled);

  bool test_run() const;
  void set_test_run(bool enabled);

  /// Registers a callback invoked with the changed GSettings key name whenever
  /// any setting is modified (including external dconf/gsettings writes).
  void add_change_listener(std::function<void(const std::string& key)> cb);

 private:
  std::string get_string(const char* key, const char* fallback) const;
  static void on_gsettings_changed(GSettings* settings,
                                   gchar* key,
                                   gpointer user_data);

  GSettings* settings_ = nullptr;
  gulong changed_handler_id_ = 0;
  std::vector<std::function<void(const std::string&)>> listeners_;
};

}  // namespace lull
