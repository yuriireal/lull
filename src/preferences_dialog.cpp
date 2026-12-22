// SPDX-License-Identifier: GPL-3.0-or-later

#include "preferences_dialog.hpp"

#include "disk_monitor.hpp"
#include "network_monitor.hpp"
#include "types.hpp"

#include <glib/gi18n.h>

#include <algorithm>
#include <string>
#include <vector>

namespace lull {

namespace {

/// Signal context owned by the returned AdwNavigationPage via g_object_weak_ref.
struct PrefsState {
  Settings* settings;
  std::vector<std::string> interface_ids;
  std::vector<std::string> disk_ids;
  std::vector<GtkWidget*> disk_dependent_rows;
};

void on_prefs_destroyed(gpointer data, GObject* /*where_the_object_was*/) {
  delete static_cast<PrefsState*>(data);
}

// --- Signal handlers ---

void on_direction_selected(GObject* obj, GParamSpec* /*pspec*/, gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
  s->settings->set_traffic_direction(static_cast<TrafficDirection>(idx));
}

void on_interface_selected(GObject* obj, GParamSpec* /*pspec*/, gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
  if (idx < s->interface_ids.size()) {
    s->settings->set_network_interface(s->interface_ids[idx]);
  }
}

void on_threshold_value_changed(GObject* obj,
                                GParamSpec* /*pspec*/,
                                gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  s->settings->set_threshold_value(
      static_cast<int>(adw_spin_row_get_value(ADW_SPIN_ROW(obj))));
}

void on_threshold_unit_selected(GObject* obj,
                                GParamSpec* /*pspec*/,
                                gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
  s->settings->set_threshold_unit(static_cast<ThresholdUnit>(idx));
}

void on_watch_disk_toggled(GObject* obj, GParamSpec* /*pspec*/, gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  bool active = adw_switch_row_get_active(ADW_SWITCH_ROW(obj)) != FALSE;
  s->settings->set_watch_disk(active);
  for (GtkWidget* row : s->disk_dependent_rows) {
    gtk_widget_set_sensitive(row, active ? TRUE : FALSE);
  }
}

void on_disk_direction_selected(GObject* obj,
                                GParamSpec* /*pspec*/,
                                gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
  s->settings->set_disk_direction(static_cast<DiskDirection>(idx));
}

void on_disk_device_selected(GObject* obj,
                             GParamSpec* /*pspec*/,
                             gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
  if (idx < s->disk_ids.size()) {
    s->settings->set_disk_device(s->disk_ids[idx]);
  }
}

void on_disk_threshold_value_changed(GObject* obj,
                                     GParamSpec* /*pspec*/,
                                     gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  s->settings->set_disk_threshold_value(
      static_cast<int>(adw_spin_row_get_value(ADW_SPIN_ROW(obj))));
}

void on_disk_threshold_unit_selected(GObject* obj,
                                     GParamSpec* /*pspec*/,
                                     gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
  s->settings->set_disk_threshold_unit(static_cast<ThresholdUnit>(idx));
}

void on_idle_duration_changed(GObject* obj,
                              GParamSpec* /*pspec*/,
                              gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  s->settings->set_idle_duration_sec(
      static_cast<int>(adw_spin_row_get_value(ADW_SPIN_ROW(obj))));
}

void on_warning_duration_changed(GObject* obj,
                                 GParamSpec* /*pspec*/,
                                 gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  s->settings->set_warning_duration_sec(
      static_cast<int>(adw_spin_row_get_value(ADW_SPIN_ROW(obj))));
}

void on_prevent_sleep_toggled(GObject* obj,
                              GParamSpec* /*pspec*/,
                              gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  bool active = adw_switch_row_get_active(ADW_SWITCH_ROW(obj)) != FALSE;
  s->settings->set_prevent_sleep(active);
}

void on_test_run_toggled(GObject* obj, GParamSpec* /*pspec*/, gpointer data) {
  auto* s = static_cast<PrefsState*>(data);
  bool active = adw_switch_row_get_active(ADW_SWITCH_ROW(obj)) != FALSE;
  s->settings->set_test_run(active);
}

// --- Row builders (handle GObject ownership cleanly) ---

GtkWidget* add_combo_row(AdwPreferencesGroup* group,
                         const char* icon_name,
                         const char* title,
                         const char* const* items,
                         guint selected,
                         GCallback on_selected,
                         PrefsState* state) {
  AdwComboRow* row = ADW_COMBO_ROW(adw_combo_row_new());
  adw_action_row_add_prefix(ADW_ACTION_ROW(row),
                            gtk_image_new_from_icon_name(icon_name));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);

  // GtkStringList is a non-floating GObject and adw_combo_row_set_model() takes
  // its own ref, so drop our initial reference immediately.
  GtkStringList* model = gtk_string_list_new(items);
  adw_combo_row_set_model(row, G_LIST_MODEL(model));
  g_object_unref(model);

  adw_combo_row_set_selected(row, selected);
  g_signal_connect(row, "notify::selected", on_selected, state);
  adw_preferences_group_add(group, GTK_WIDGET(row));
  return GTK_WIDGET(row);
}

GtkWidget* add_device_combo_row(AdwPreferencesGroup* group,
                                const char* icon_name,
                                const char* title,
                                const std::string& current_id,
                                std::vector<std::string> detected,
                                std::vector<std::string>& out_ids,
                                GCallback on_selected,
                                PrefsState* state) {
  GtkStringList* model = gtk_string_list_new(nullptr);
  gtk_string_list_append(model, _("Automatic (Physical)"));
  out_ids.push_back("auto");

  // Preserve a previously saved interface/drive even if currently unplugged so
  // opening Preferences does not silently overwrite the user's selection.
  if (current_id != "auto" &&
      std::find(detected.begin(), detected.end(), current_id) ==
          detected.end()) {
    detected.push_back(current_id);
  }

  guint selected_idx = 0;
  for (const auto& name : detected) {
    gtk_string_list_append(model, name.c_str());
    out_ids.push_back(name);
    if (name == current_id) {
      selected_idx = static_cast<guint>(out_ids.size() - 1);
    }
  }

  AdwComboRow* row = ADW_COMBO_ROW(adw_combo_row_new());
  adw_action_row_add_prefix(ADW_ACTION_ROW(row),
                            gtk_image_new_from_icon_name(icon_name));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
  // Drop our initial non-floating reference now that the combo row owns one.
  adw_combo_row_set_model(row, G_LIST_MODEL(model));
  g_object_unref(model);

  adw_combo_row_set_selected(row, selected_idx);
  g_signal_connect(row, "notify::selected", on_selected, state);
  adw_preferences_group_add(group, GTK_WIDGET(row));
  return GTK_WIDGET(row);
}

GtkWidget* add_spin_row(AdwPreferencesGroup* group,
                        const char* icon_name,
                        const char* title,
                        const char* subtitle,
                        int value,
                        int lower,
                        int upper,
                        int step,
                        int page_step,
                        GCallback on_changed,
                        PrefsState* state) {
  GtkAdjustment* adj =
      gtk_adjustment_new(value, lower, upper, step, page_step, 0);
  AdwSpinRow* row = ADW_SPIN_ROW(adw_spin_row_new(adj, 1.0, 0));
  adw_action_row_add_prefix(ADW_ACTION_ROW(row),
                            gtk_image_new_from_icon_name(icon_name));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
  adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
  g_signal_connect(row, "notify::value", on_changed, state);
  adw_preferences_group_add(group, GTK_WIDGET(row));
  return GTK_WIDGET(row);
}

GtkWidget* add_switch_row(AdwPreferencesGroup* group,
                          const char* icon_name,
                          const char* title,
                          const char* subtitle,
                          bool active,
                          GCallback on_toggled,
                          PrefsState* state) {
  AdwSwitchRow* row = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_action_row_add_prefix(ADW_ACTION_ROW(row),
                            gtk_image_new_from_icon_name(icon_name));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
  adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
  adw_switch_row_set_active(row, active ? TRUE : FALSE);
  g_signal_connect(row, "notify::active", on_toggled, state);
  adw_preferences_group_add(group, GTK_WIDGET(row));
  return GTK_WIDGET(row);
}

AdwPreferencesGroup* add_group(AdwPreferencesPage* page,
                               const char* title,
                               const char* description = nullptr) {
  AdwPreferencesGroup* group =
      ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(group, title);
  if (description != nullptr) {
    adw_preferences_group_set_description(group, description);
  }
  adw_preferences_page_add(page, group);
  return group;
}

}  // namespace

AdwNavigationPage* create_preferences_page(Settings& settings) {
  AdwToolbarView* toolbar_view = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
  adw_toolbar_view_add_top_bar(toolbar_view, adw_header_bar_new());

  AdwNavigationPage* nav_page =
      adw_navigation_page_new(GTK_WIDGET(toolbar_view), _("Preferences"));
  adw_navigation_page_set_tag(nav_page, "preferences");

  auto* state = new PrefsState{&settings, {}, {}, {}};
  g_object_weak_ref(G_OBJECT(nav_page), on_prefs_destroyed, state);

  AdwPreferencesPage* page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
  adw_toolbar_view_set_content(toolbar_view, GTK_WIDGET(page));

  const char* const unit_items[] = {_("KB/s"), _("MB/s"), nullptr};

  // --- Network ---
  AdwPreferencesGroup* net_group = add_group(
      page, _("Network"),
      _("Choose which traffic to watch and when it counts as idle."));

  const char* const dir_items[] = {_("Download"), _("Upload"),
                                   _("Download & Upload"), nullptr};
  add_combo_row(net_group, "network-transmit-receive-symbolic",
                _("Traffic Direction"), dir_items,
                static_cast<guint>(settings.traffic_direction()),
                G_CALLBACK(on_direction_selected), state);

  add_device_combo_row(net_group, "network-wired-symbolic",
                       _("Network Interface"), settings.network_interface(),
                       NetworkMonitor::list_interfaces(), state->interface_ids,
                       G_CALLBACK(on_interface_selected), state);

  add_spin_row(net_group, "network-receive-symbolic", _("Speed Threshold"),
               _("Traffic below this rate starts the countdown"),
               settings.threshold_value(), 1, 100000, 10, 100,
               G_CALLBACK(on_threshold_value_changed), state);

  add_combo_row(net_group, "preferences-other-symbolic", _("Threshold Unit"),
                unit_items, static_cast<guint>(settings.threshold_unit()),
                G_CALLBACK(on_threshold_unit_selected), state);

  // --- Disk ---
  AdwPreferencesGroup* disk_group =
      add_group(page, _("Disk"),
                _("Wait for disk activity to settle alongside network."));

  const bool disk_enabled = settings.watch_disk();
  add_switch_row(disk_group, "drive-harddisk-symbolic",
                 _("Watch Disk Activity"),
                 _("Both network and disk must drop below threshold"),
                 disk_enabled, G_CALLBACK(on_watch_disk_toggled), state);

  const char* const disk_dir_items[] = {_("Read & Write"), _("Read"),
                                        _("Write"), nullptr};
  state->disk_dependent_rows = {
      add_combo_row(disk_group, "drive-multidisk-symbolic", _("Disk Activity"),
                    disk_dir_items,
                    static_cast<guint>(settings.disk_direction()),
                    G_CALLBACK(on_disk_direction_selected), state),
      add_device_combo_row(disk_group, "drive-harddisk-symbolic",
                           _("Disk Device"), settings.disk_device(),
                           DiskMonitor::list_disks(), state->disk_ids,
                           G_CALLBACK(on_disk_device_selected), state),
      add_spin_row(disk_group, "document-save-symbolic",
                   _("Disk Speed Threshold"),
                   _("Disk I/O below this rate counts as idle"),
                   settings.disk_threshold_value(), 1, 100000, 1, 10,
                   G_CALLBACK(on_disk_threshold_value_changed), state),
      add_combo_row(disk_group, "preferences-other-symbolic",
                    _("Disk Threshold Unit"), unit_items,
                    static_cast<guint>(settings.disk_threshold_unit()),
                    G_CALLBACK(on_disk_threshold_unit_selected), state),
  };
  for (GtkWidget* row : state->disk_dependent_rows) {
    gtk_widget_set_sensitive(row, disk_enabled ? TRUE : FALSE);
  }

  // --- Timing & Safety ---
  // AdwPreferencesGroup titles parse Pango markup, so '&' must be escaped.
  AdwPreferencesGroup* timing_group =
      add_group(page, _("Timing &amp; Safety"));

  add_spin_row(timing_group, "alarm-symbolic", _("Low Activity Duration"),
               _("Seconds below threshold before warning"),
               settings.idle_duration_sec(), 5, 3600, 5, 30,
               G_CALLBACK(on_idle_duration_changed), state);

  add_spin_row(timing_group, "preferences-system-notifications-symbolic",
               _("Warning Popup Duration"),
               _("Seconds to cancel before executing power action"),
               settings.warning_duration_sec(), 5, 120, 5, 15,
               G_CALLBACK(on_warning_duration_changed), state);

  add_switch_row(timing_group, "weather-clear-night-symbolic",
                 _("Prevent Sleep"), _("Keep the computer awake while active"),
                 settings.prevent_sleep(), G_CALLBACK(on_prevent_sleep_toggled),
                 state);

  add_switch_row(timing_group, "system-run-symbolic", _("Test Mode"),
                 _("Simulate power action without executing"),
                 settings.test_run(), G_CALLBACK(on_test_run_toggled), state);

  return nav_page;
}

}  // namespace lull
