// SPDX-License-Identifier: GPL-3.0-or-later

#include "settings.hpp"

#include <filesystem>
#include <unistd.h>

namespace lull {

namespace {

/// Resolves the GSettings schema from standard XDG directories first, then
/// probes adjacent build directories so `./builddir/lull` works uninstalled.
GSettingsSchema* lookup_schema_with_local_fallback(const char* schema_id) {
  GSettingsSchemaSource* default_src = g_settings_schema_source_get_default();
  if (default_src != nullptr) {
    if (GSettingsSchema* schema =
            g_settings_schema_source_lookup(default_src, schema_id, TRUE)) {
      return schema;
    }
  }

  // Fallback for running uninstalled from a Meson build directory.
  std::vector<std::filesystem::path> candidate_dirs;
  char exe_buf[4096];
  ssize_t len = readlink("/proc/self/exe", exe_buf, sizeof(exe_buf) - 1);
  if (len > 0) {
    exe_buf[len] = '\0';
    std::filesystem::path exe_dir = std::filesystem::path(exe_buf).parent_path();
    candidate_dirs.push_back(exe_dir / "data");
    candidate_dirs.push_back(exe_dir.parent_path() / "data");
  }
  candidate_dirs.push_back(std::filesystem::current_path() / "data");
  candidate_dirs.push_back(std::filesystem::current_path() / "builddir" / "data");

  for (const auto& dir : candidate_dirs) {
    if (!std::filesystem::exists(dir / "gschemas.compiled")) {
      continue;
    }
    GError* err = nullptr;
    GSettingsSchemaSource* local_src = g_settings_schema_source_new_from_directory(
        dir.c_str(), default_src, FALSE, &err);
    if (err != nullptr) {
      g_error_free(err);
      continue;
    }
    if (local_src != nullptr) {
      GSettingsSchema* schema =
          g_settings_schema_source_lookup(local_src, schema_id, FALSE);
      g_settings_schema_source_unref(local_src);
      if (schema != nullptr) {
        return schema;
      }
    }
  }
  return nullptr;
}

}  // namespace

Settings::Settings() {
  GSettingsSchema* schema = lookup_schema_with_local_fallback(kSchemaId);
  if (schema != nullptr) {
    settings_ = g_settings_new_full(schema, nullptr, nullptr);
    g_settings_schema_unref(schema);
  } else {
    settings_ = g_settings_new(kSchemaId);
  }

  changed_handler_id_ = g_signal_connect(
      settings_, "changed", G_CALLBACK(on_gsettings_changed), this);
}

Settings::~Settings() {
  if (settings_ != nullptr) {
    if (changed_handler_id_ != 0) {
      g_signal_handler_disconnect(settings_, changed_handler_id_);
    }
    g_object_unref(settings_);
  }
}

void Settings::on_gsettings_changed(GSettings* /*settings*/,
                                    gchar* key,
                                    gpointer user_data) {
  auto* self = static_cast<Settings*>(user_data);
  std::string key_str = key ? key : "";
  for (const auto& cb : self->listeners_) {
    if (cb) {
      cb(key_str);
    }
  }
}

void Settings::add_change_listener(
    std::function<void(const std::string& key)> cb) {
  listeners_.push_back(std::move(cb));
}

std::string Settings::get_string(const char* key, const char* fallback) const {
  gchar* val = g_settings_get_string(settings_, key);
  std::string result = (val != nullptr) ? val : fallback;
  g_free(val);
  return result;
}

PowerAction Settings::power_action() const {
  return action_from_key(get_string("power-action", "sleep"));
}

void Settings::set_power_action(PowerAction action) {
  g_settings_set_string(settings_, "power-action", action_to_key(action));
}

TrafficDirection Settings::traffic_direction() const {
  return direction_from_key(get_string("traffic-direction", "download"));
}

void Settings::set_traffic_direction(TrafficDirection dir) {
  g_settings_set_string(settings_, "traffic-direction", direction_to_key(dir));
}

std::string Settings::network_interface() const {
  return get_string("network-interface", "auto");
}

void Settings::set_network_interface(const std::string& iface) {
  g_settings_set_string(settings_, "network-interface", iface.c_str());
}

int Settings::threshold_value() const {
  return g_settings_get_int(settings_, "threshold-value");
}

void Settings::set_threshold_value(int value) {
  g_settings_set_int(settings_, "threshold-value", value);
}

ThresholdUnit Settings::threshold_unit() const {
  return unit_from_key(get_string("threshold-unit", "kbps"));
}

void Settings::set_threshold_unit(ThresholdUnit unit) {
  g_settings_set_string(settings_, "threshold-unit", unit_to_key(unit));
}

double Settings::threshold_bytes_per_sec() const {
  return threshold_to_bytes_per_sec(threshold_value(), threshold_unit());
}

bool Settings::watch_disk() const {
  return g_settings_get_boolean(settings_, "watch-disk") != FALSE;
}

void Settings::set_watch_disk(bool enabled) {
  g_settings_set_boolean(settings_, "watch-disk", enabled ? TRUE : FALSE);
}

DiskDirection Settings::disk_direction() const {
  return disk_direction_from_key(get_string("disk-direction", "both"));
}

void Settings::set_disk_direction(DiskDirection dir) {
  g_settings_set_string(settings_, "disk-direction",
                        disk_direction_to_key(dir));
}

std::string Settings::disk_device() const {
  return get_string("disk-device", "auto");
}

void Settings::set_disk_device(const std::string& device) {
  g_settings_set_string(settings_, "disk-device", device.c_str());
}

int Settings::disk_threshold_value() const {
  return g_settings_get_int(settings_, "disk-threshold-value");
}

void Settings::set_disk_threshold_value(int value) {
  g_settings_set_int(settings_, "disk-threshold-value", value);
}

ThresholdUnit Settings::disk_threshold_unit() const {
  return unit_from_key(get_string("disk-threshold-unit", "mbps"));
}

void Settings::set_disk_threshold_unit(ThresholdUnit unit) {
  g_settings_set_string(settings_, "disk-threshold-unit", unit_to_key(unit));
}

double Settings::disk_threshold_bytes_per_sec() const {
  return threshold_to_bytes_per_sec(disk_threshold_value(),
                                    disk_threshold_unit());
}

int Settings::idle_duration_sec() const {
  return g_settings_get_int(settings_, "idle-duration");
}

void Settings::set_idle_duration_sec(int seconds) {
  g_settings_set_int(settings_, "idle-duration", seconds);
}

int Settings::warning_duration_sec() const {
  return g_settings_get_int(settings_, "warning-duration");
}

void Settings::set_warning_duration_sec(int seconds) {
  g_settings_set_int(settings_, "warning-duration", seconds);
}

bool Settings::prevent_sleep() const {
  return g_settings_get_boolean(settings_, "prevent-sleep") != FALSE;
}

void Settings::set_prevent_sleep(bool enabled) {
  g_settings_set_boolean(settings_, "prevent-sleep", enabled ? TRUE : FALSE);
}

bool Settings::test_run() const {
  return g_settings_get_boolean(settings_, "test-run") != FALSE;
}

void Settings::set_test_run(bool enabled) {
  g_settings_set_boolean(settings_, "test-run", enabled ? TRUE : FALSE);
}

}  // namespace lull
