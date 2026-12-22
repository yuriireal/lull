// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"

#include "preferences_dialog.hpp"
#include "types.hpp"

#include <gio/gdesktopappinfo.h>
#include <glib/gi18n.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace lull {

namespace {
constexpr const char* kNotificationId = "lull-power-warning";

const char* icon_for_action(PowerAction action) {
  switch (action) {
    case PowerAction::Sleep:
      return "weather-clear-night-symbolic";
    case PowerAction::ShutDown:
      return "system-shutdown-symbolic";
    case PowerAction::Restart:
      return "view-refresh-symbolic";
  }
  return "weather-clear-night-symbolic";
}
}  // namespace

MainWindow::MainWindow(AdwApplication* app, Settings& settings)
    : app_(app), settings_(settings) {
  reload_cached_settings();
  build_ui();

  settings_.add_change_listener([this](const std::string& key) {
    reload_cached_settings();
    if (key == "traffic-direction" || key == "network-interface") {
      monitor_.reset();
    }
    if (key == "watch-disk" || key == "disk-direction" ||
        key == "disk-device") {
      disk_monitor_.reset();
      last_disk_bps_ = 0.0;
    }
    if (key == "prevent-sleep") {
      if (cached_.prevent_sleep && is_armed()) {
        acquire_sleep_inhibit();
      } else {
        release_sleep_inhibit();
      }
    }
    if (key == "power-action") {
      updating_action_row_ = true;
      adw_combo_row_set_selected(action_row_,
                                 static_cast<guint>(cached_.power_action));
      updating_action_row_ = false;
      update_action_icon();
    }
    refresh_settings_display();
    update_ui_for_state(last_speed_bps_, last_disk_bps_);
  });

  ensure_timer_running();
  refresh_settings_display();
  update_action_icon();
  update_ui_for_state(0.0, 0.0);
}

MainWindow::~MainWindow() {
  stop_smooth_countdown();
  stop_timer();
  release_sleep_inhibit();
  withdraw_warning_notification();
  cleanup_fdo_notification_subscription();
}

bool MainWindow::is_armed() const {
  const MonitorState st = state_machine_.state();
  return st != MonitorState::Disarmed && st != MonitorState::Triggered;
}

void MainWindow::build_ui() {
  window_ =
      ADW_APPLICATION_WINDOW(adw_application_window_new(GTK_APPLICATION(app_)));
  gtk_window_set_title(GTK_WINDOW(window_), "Lull");
  gtk_window_set_default_size(GTK_WINDOW(window_), 440, 480);
  gtk_window_set_resizable(GTK_WINDOW(window_), TRUE);
  g_signal_connect(window_, "map", G_CALLBACK(on_window_map), this);
  g_signal_connect(window_, "unmap", G_CALLBACK(on_window_unmap), this);
  g_signal_connect(window_, "close-request", G_CALLBACK(on_close_request),
                   this);

  nav_view_ = ADW_NAVIGATION_VIEW(adw_navigation_view_new());
  adw_navigation_view_set_pop_on_escape(nav_view_, TRUE);
  adw_application_window_set_content(window_, GTK_WIDGET(nav_view_));

  // --- Main Navigation Page ---
  AdwToolbarView* toolbar_view = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
  adw_toolbar_view_set_bottom_bar_style(toolbar_view, ADW_TOOLBAR_FLAT);

  AdwHeaderBar* header = ADW_HEADER_BAR(adw_header_bar_new());
  adw_header_bar_set_title_widget(header,
                                  GTK_WIDGET(adw_window_title_new("Lull", "")));

  GMenu* menu = g_menu_new();
  g_menu_append(menu, _("_Preferences"), "app.preferences");
#if ADW_CHECK_VERSION(1, 8, 0)
  g_menu_append(menu, _("_Keyboard Shortcuts"), "app.shortcuts");
#endif
  g_menu_append(menu, _("_About Lull"), "app.about");

  GtkMenuButton* menu_btn = GTK_MENU_BUTTON(gtk_menu_button_new());
  gtk_menu_button_set_primary(menu_btn, TRUE);
  gtk_menu_button_set_icon_name(menu_btn, "open-menu-symbolic");
  gtk_widget_set_tooltip_text(GTK_WIDGET(menu_btn), _("Main Menu"));
  gtk_menu_button_set_menu_model(menu_btn, G_MENU_MODEL(menu));
  g_object_unref(menu);
  adw_header_bar_pack_end(header, GTK_WIDGET(menu_btn));

  adw_toolbar_view_add_top_bar(toolbar_view, GTK_WIDGET(header));

  // Optional Test Mode banner right beneath the header bar
  test_run_banner_ = ADW_BANNER(adw_banner_new(_("Test Mode Active")));
  adw_banner_set_button_label(test_run_banner_, _("Disable"));
  adw_banner_set_revealed(test_run_banner_, FALSE);
  g_signal_connect(test_run_banner_, "button-clicked",
                   G_CALLBACK(on_test_run_banner_clicked), this);
  adw_toolbar_view_add_top_bar(toolbar_view, GTK_WIDGET(test_run_banner_));

  // Scope AdwToastOverlay to the content area above the bottom bar so floating
  // toasts never obscure the centered Start/Stop pill button.
  GtkBox* content = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 18));
  gtk_widget_set_margin_start(GTK_WIDGET(content), 20);
  gtk_widget_set_margin_end(GTK_WIDGET(content), 20);
  gtk_widget_set_margin_top(GTK_WIDGET(content), 16);
  gtk_widget_set_margin_bottom(GTK_WIDGET(content), 12);

  AdwClamp* clamp = ADW_CLAMP(adw_clamp_new());
  adw_clamp_set_maximum_size(clamp, 460);
  adw_clamp_set_child(clamp, GTK_WIDGET(content));

  GtkScrolledWindow* scroller = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
  gtk_scrolled_window_set_policy(scroller, GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_propagate_natural_height(scroller, TRUE);
  gtk_scrolled_window_set_child(scroller, GTK_WIDGET(clamp));

  toast_overlay_ = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
  adw_toast_overlay_set_child(toast_overlay_, GTK_WIDGET(scroller));
  adw_toolbar_view_set_content(toolbar_view, GTK_WIDGET(toast_overlay_));

  gtk_box_append(content, build_telemetry_card());
  gtk_box_append(content, build_controls_list());

  GtkBox* bottom_bar = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0));
  gtk_widget_set_halign(GTK_WIDGET(bottom_bar), GTK_ALIGN_CENTER);
  gtk_widget_set_margin_top(GTK_WIDGET(bottom_bar), 8);
  gtk_widget_set_margin_bottom(GTK_WIDGET(bottom_bar), 22);
  gtk_box_append(bottom_bar, build_action_pill());
  adw_toolbar_view_add_bottom_bar(toolbar_view, GTK_WIDGET(bottom_bar));

  AdwNavigationPage* main_page =
      adw_navigation_page_new(GTK_WIDGET(toolbar_view), "Lull");
  adw_navigation_page_set_tag(main_page, "main");
  adw_navigation_view_add(nav_view_, main_page);
}

GtkWidget* MainWindow::build_telemetry_card() {
  GtkBox* card = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 8));
  gtk_widget_add_css_class(GTK_WIDGET(card), "card");
  gtk_widget_add_css_class(GTK_WIDGET(card), "monitor-card");

  hero_label_ = GTK_LABEL(gtk_label_new(_("Ready")));
  gtk_widget_add_css_class(GTK_WIDGET(hero_label_), "hero-readout");
  gtk_label_set_ellipsize(hero_label_, PANGO_ELLIPSIZE_END);
  gtk_widget_set_halign(GTK_WIDGET(hero_label_), GTK_ALIGN_CENTER);
  gtk_box_append(card, GTK_WIDGET(hero_label_));

  GtkBox* telemetry_row = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8));
  gtk_widget_set_halign(GTK_WIDGET(telemetry_row), GTK_ALIGN_CENTER);

  net_metric_box_ = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5));
  gtk_widget_set_tooltip_text(GTK_WIDGET(net_metric_box_),
                              _("Network activity"));
  GtkImage* net_icon = GTK_IMAGE(
      gtk_image_new_from_icon_name("network-transmit-receive-symbolic"));
  gtk_image_set_pixel_size(net_icon, 14);
  gtk_widget_add_css_class(GTK_WIDGET(net_icon), "speed-sublabel");
  gtk_box_append(net_metric_box_, GTK_WIDGET(net_icon));

  speed_label_ = GTK_LABEL(gtk_label_new("0 B/s"));
  gtk_widget_add_css_class(GTK_WIDGET(speed_label_), "speed-sublabel");
  gtk_accessible_update_property(GTK_ACCESSIBLE(speed_label_),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL,
                                 _("Network speed"), -1);
  gtk_box_append(net_metric_box_, GTK_WIDGET(speed_label_));
  gtk_box_append(telemetry_row, GTK_WIDGET(net_metric_box_));

  disk_telemetry_box_ = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6));
  GtkLabel* sep_label = GTK_LABEL(gtk_label_new("·"));
  gtk_widget_add_css_class(GTK_WIDGET(sep_label), "speed-sublabel");
  gtk_box_append(disk_telemetry_box_, GTK_WIDGET(sep_label));

  disk_metric_box_ = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5));
  gtk_widget_set_tooltip_text(GTK_WIDGET(disk_metric_box_), _("Disk activity"));
  GtkImage* disk_icon =
      GTK_IMAGE(gtk_image_new_from_icon_name("drive-harddisk-symbolic"));
  gtk_image_set_pixel_size(disk_icon, 14);
  gtk_widget_add_css_class(GTK_WIDGET(disk_icon), "speed-sublabel");
  gtk_box_append(disk_metric_box_, GTK_WIDGET(disk_icon));

  disk_speed_label_ = GTK_LABEL(gtk_label_new("0 B/s"));
  gtk_widget_add_css_class(GTK_WIDGET(disk_speed_label_), "speed-sublabel");
  gtk_accessible_update_property(GTK_ACCESSIBLE(disk_speed_label_),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL,
                                 _("Disk speed"), -1);
  gtk_box_append(disk_metric_box_, GTK_WIDGET(disk_speed_label_));
  gtk_box_append(disk_telemetry_box_, GTK_WIDGET(disk_metric_box_));
  gtk_box_append(telemetry_row, GTK_WIDGET(disk_telemetry_box_));

  gtk_box_append(card, GTK_WIDGET(telemetry_row));
  return GTK_WIDGET(card);
}

GtkWidget* MainWindow::build_controls_list() {
  GtkListBox* controls_list = GTK_LIST_BOX(gtk_list_box_new());
  gtk_list_box_set_selection_mode(controls_list, GTK_SELECTION_NONE);
  gtk_widget_add_css_class(GTK_WIDGET(controls_list), "boxed-list");

  const char* const action_items[] = {_("Sleep"), _("Shut Down"), _("Restart"),
                                      nullptr};
  action_row_ = ADW_COMBO_ROW(adw_combo_row_new());
  action_icon_ = GTK_IMAGE(gtk_image_new_from_icon_name(
      icon_for_action(settings_.power_action())));
  adw_action_row_add_prefix(ADW_ACTION_ROW(action_row_),
                            GTK_WIDGET(action_icon_));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(action_row_), _("Action"));

  // Drop our non-floating ref; adw_combo_row_set_model() takes its own.
  GtkStringList* action_model = gtk_string_list_new(action_items);
  adw_combo_row_set_model(action_row_, G_LIST_MODEL(action_model));
  g_object_unref(action_model);

  adw_combo_row_set_selected(action_row_,
                             static_cast<guint>(settings_.power_action()));
  g_signal_connect(action_row_, "notify::selected",
                   G_CALLBACK(on_action_selected), this);
  gtk_list_box_append(controls_list, GTK_WIDGET(action_row_));

  rule_row_ = ADW_ACTION_ROW(adw_action_row_new());
  // Disable Pango markup so literal '<' in "Net < 100 KB/s" is rendered safely.
  adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(rule_row_), FALSE);
  adw_action_row_add_prefix(rule_row_,
                            gtk_image_new_from_icon_name("alarm-symbolic"));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(rule_row_), _("Trigger"));
  adw_action_row_add_suffix(rule_row_,
                            gtk_image_new_from_icon_name("go-next-symbolic"));
  gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(rule_row_), TRUE);
  g_signal_connect(rule_row_, "activated", G_CALLBACK(on_rule_row_activated),
                   this);
  gtk_list_box_append(controls_list, GTK_WIDGET(rule_row_));

  return GTK_WIDGET(controls_list);
}

GtkWidget* MainWindow::build_action_pill() {
  GtkOverlay* pill_overlay = GTK_OVERLAY(gtk_overlay_new());

  progress_bar_ = GTK_PROGRESS_BAR(gtk_progress_bar_new());
  gtk_widget_set_hexpand(GTK_WIDGET(progress_bar_), TRUE);
  gtk_widget_set_vexpand(GTK_WIDGET(progress_bar_), TRUE);
  gtk_widget_set_halign(GTK_WIDGET(progress_bar_), GTK_ALIGN_FILL);
  gtk_widget_set_valign(GTK_WIDGET(progress_bar_), GTK_ALIGN_FILL);
  // Let clicks pass through the overlay progress bar to the parent GtkButton.
  gtk_widget_set_can_target(GTK_WIDGET(progress_bar_), FALSE);
  gtk_widget_set_visible(GTK_WIDGET(progress_bar_), FALSE);
  gtk_progress_bar_set_fraction(progress_bar_, 0.0);
  gtk_overlay_set_child(pill_overlay, GTK_WIDGET(progress_bar_));

  toggle_content_ = ADW_BUTTON_CONTENT(adw_button_content_new());
  adw_button_content_set_icon_name(toggle_content_,
                                   "media-playback-start-symbolic");
  adw_button_content_set_label(toggle_content_, _("Start"));
  gtk_widget_add_css_class(GTK_WIDGET(toggle_content_), "pill-content");
  gtk_widget_set_halign(GTK_WIDGET(toggle_content_), GTK_ALIGN_CENTER);
  gtk_widget_set_valign(GTK_WIDGET(toggle_content_), GTK_ALIGN_CENTER);
  gtk_overlay_add_overlay(pill_overlay, GTK_WIDGET(toggle_content_));

  toggle_button_ = GTK_BUTTON(gtk_button_new());
  gtk_button_set_child(toggle_button_, GTK_WIDGET(pill_overlay));
  // Clip the full-bleed inner GtkProgressBar to the button's rounded pill edges.
  gtk_widget_set_overflow(GTK_WIDGET(toggle_button_), GTK_OVERFLOW_HIDDEN);
  gtk_widget_set_halign(GTK_WIDGET(toggle_button_), GTK_ALIGN_CENTER);
  gtk_widget_add_css_class(GTK_WIDGET(toggle_button_), "pill");
  gtk_widget_add_css_class(GTK_WIDGET(toggle_button_), "action-pill");
  gtk_widget_add_css_class(GTK_WIDGET(toggle_button_), "suggested-action");
  g_signal_connect(toggle_button_, "clicked", G_CALLBACK(on_toggle_clicked),
                   this);
  return GTK_WIDGET(toggle_button_);
}

void MainWindow::present() {
  gtk_window_present(GTK_WINDOW(window_));
}

void MainWindow::open_preferences() {
  AdwNavigationPage* visible = adw_navigation_view_get_visible_page(nav_view_);
  if (visible != nullptr) {
    const char* tag = adw_navigation_page_get_tag(visible);
    if (tag != nullptr && std::string_view(tag) == "preferences") {
      return;
    }
  }
  AdwNavigationPage* prefs_page = create_preferences_page(settings_);
  adw_navigation_view_push(nav_view_, prefs_page);
}

void MainWindow::cancel_active_warning() {
  if (state_machine_.state() == MonitorState::WarningPopup ||
      warning_dialog_ != nullptr) {
    state_machine_.cancel_warning();
    release_sleep_inhibit();
    close_warning_popup();
    withdraw_warning_notification();
    update_ui_for_state(last_speed_bps_, last_disk_bps_);
    show_toast(_("Power action cancelled"));
  }
}

void MainWindow::request_quit() {
  if (!is_armed() || allow_close_) {
    allow_close_ = true;
    release_sleep_inhibit();
    g_application_quit(G_APPLICATION(app_));
    return;
  }
  show_quit_confirmation();
}

void MainWindow::reload_cached_settings() {
  cached_.power_action = settings_.power_action();
  cached_.traffic_direction = settings_.traffic_direction();
  cached_.network_interface = settings_.network_interface();
  cached_.threshold_value = settings_.threshold_value();
  cached_.threshold_unit = settings_.threshold_unit();
  cached_.threshold_bps =
      threshold_to_bytes_per_sec(cached_.threshold_value, cached_.threshold_unit);
  cached_.watch_disk = settings_.watch_disk();
  cached_.disk_direction = settings_.disk_direction();
  cached_.disk_device = settings_.disk_device();
  cached_.disk_threshold_value = settings_.disk_threshold_value();
  cached_.disk_threshold_unit = settings_.disk_threshold_unit();
  cached_.disk_threshold_bps = threshold_to_bytes_per_sec(
      cached_.disk_threshold_value, cached_.disk_threshold_unit);
  cached_.idle_duration_sec = settings_.idle_duration_sec();
  cached_.warning_duration_sec = settings_.warning_duration_sec();
  cached_.prevent_sleep = settings_.prevent_sleep();
  cached_.test_run = settings_.test_run();
}

void MainWindow::acquire_sleep_inhibit() {
  if (!cached_.prevent_sleep || checking_capability_) {
    return;
  }
  if (inhibit_cookie_ == 0 && app_ != nullptr) {
    const char* reason =
        cached_.watch_disk
            ? _("Waiting for network and disk activity to drop")
            : _("Waiting for network activity to drop");
    inhibit_cookie_ = gtk_application_inhibit(
        GTK_APPLICATION(app_), GTK_WINDOW(window_),
        static_cast<GtkApplicationInhibitFlags>(GTK_APPLICATION_INHIBIT_IDLE |
                                                GTK_APPLICATION_INHIBIT_SUSPEND),
        reason);
  }
}

void MainWindow::release_sleep_inhibit() {
  if (inhibit_cookie_ != 0 && app_ != nullptr) {
    gtk_application_uninhibit(GTK_APPLICATION(app_), inhibit_cookie_);
    inhibit_cookie_ = 0;
  }
}

void MainWindow::refresh_settings_display() {
  gtk_widget_set_visible(GTK_WIDGET(disk_telemetry_box_),
                         cached_.watch_disk ? TRUE : FALSE);

  std::string rule_subtitle;
  if (cached_.watch_disk) {
    g_autofree gchar* formatted = g_strdup_printf(
        _("Net < %d %s · Disk < %d %s · %ds"), cached_.threshold_value,
        _(unit_label(cached_.threshold_unit).data()),
        cached_.disk_threshold_value,
        _(unit_label(cached_.disk_threshold_unit).data()),
        cached_.idle_duration_sec);
    rule_subtitle = formatted != nullptr ? formatted : "";
  } else {
    g_autofree gchar* formatted = g_strdup_printf(
        _("Below %d %s for %ds"), cached_.threshold_value,
        _(unit_label(cached_.threshold_unit).data()),
        cached_.idle_duration_sec);
    rule_subtitle = formatted != nullptr ? formatted : "";
  }
  adw_action_row_set_subtitle(rule_row_, rule_subtitle.c_str());

  adw_banner_set_revealed(test_run_banner_, cached_.test_run ? TRUE : FALSE);
}

void MainWindow::update_action_icon() {
  if (action_icon_ != nullptr) {
    gtk_image_set_from_icon_name(action_icon_,
                                 icon_for_action(cached_.power_action));
  }
}

void MainWindow::update_ui_for_state(double current_speed_bps,
                                     double current_disk_bps) {
  std::string speed_str = format_speed(current_speed_bps);
  if (speed_str != last_speed_text_) {
    last_speed_text_ = speed_str;
    gtk_label_set_text(speed_label_, speed_str.c_str());
  }

  if (cached_.watch_disk) {
    std::string disk_str = format_speed(current_disk_bps);
    if (disk_str != last_disk_text_) {
      last_disk_text_ = disk_str;
      gtk_label_set_text(disk_speed_label_, disk_str.c_str());
    }
  }

  const MonitorState st = state_machine_.state();
  const bool armed = is_armed();
  const bool net_above = armed && (current_speed_bps >= cached_.threshold_bps);
  const bool disk_above =
      armed && cached_.watch_disk &&
      (current_disk_bps >= cached_.disk_threshold_bps);

  if (net_above != last_net_above_) {
    last_net_above_ = net_above;
    if (net_above) {
      gtk_widget_add_css_class(GTK_WIDGET(net_metric_box_), "metric-active");
    } else {
      gtk_widget_remove_css_class(GTK_WIDGET(net_metric_box_), "metric-active");
    }
  }
  if (disk_above != last_disk_above_) {
    last_disk_above_ = disk_above;
    if (disk_above) {
      gtk_widget_add_css_class(GTK_WIDGET(disk_metric_box_), "metric-active");
    } else {
      gtk_widget_remove_css_class(GTK_WIDGET(disk_metric_box_),
                                  "metric-active");
    }
  }

  const bool state_changed = !has_rendered_state_ || (st != last_visual_state_);

  auto set_hero_if_changed = [this](const std::string& text) {
    if (text != last_hero_text_) {
      last_hero_text_ = text;
      gtk_label_set_text(hero_label_, text.c_str());
    }
  };

  if (state_changed) {
    gtk_widget_remove_css_class(GTK_WIDGET(hero_label_), "hero-active");
    gtk_widget_remove_css_class(GTK_WIDGET(hero_label_), "hero-warning");
    gtk_widget_remove_css_class(GTK_WIDGET(toggle_button_), "suggested-action");
    gtk_widget_remove_css_class(GTK_WIDGET(toggle_button_),
                                "destructive-action");
    gtk_widget_remove_css_class(GTK_WIDGET(toggle_button_), "pill-loading");
  }

  switch (st) {
    case MonitorState::Disarmed:
    case MonitorState::Triggered: {
      if (state_changed) {
        stop_smooth_countdown();
        release_sleep_inhibit();
        gtk_widget_set_visible(GTK_WIDGET(progress_bar_), FALSE);
        set_progress_fraction(0.0);
        gtk_widget_add_css_class(GTK_WIDGET(toggle_button_),
                                 "suggested-action");
        adw_button_content_set_icon_name(toggle_content_,
                                         "media-playback-start-symbolic");
        adw_button_content_set_label(toggle_content_, _("Start"));
      }
      set_hero_if_changed(_("Ready"));
      break;
    }

    case MonitorState::MonitoringActive: {
      if (state_changed) {
        stop_smooth_countdown();
        acquire_sleep_inhibit();
        gtk_widget_set_visible(GTK_WIDGET(progress_bar_), FALSE);
        set_progress_fraction(0.0);
        gtk_widget_add_css_class(GTK_WIDGET(hero_label_), "hero-active");
        gtk_widget_add_css_class(GTK_WIDGET(toggle_button_),
                                 "destructive-action");
        adw_button_content_set_icon_name(toggle_content_,
                                         "media-playback-stop-symbolic");
        adw_button_content_set_label(toggle_content_, _("Stop"));
      }
      set_hero_if_changed(_("Active"));
      break;
    }

    case MonitorState::CountingDown: {
      int rem = state_machine_.idle_remaining_sec();
      if (state_changed) {
        acquire_sleep_inhibit();
        gtk_widget_set_visible(GTK_WIDGET(progress_bar_), TRUE);
        start_smooth_countdown(std::max(1, rem));
        gtk_widget_add_css_class(GTK_WIDGET(hero_label_), "hero-warning");
        gtk_widget_add_css_class(GTK_WIDGET(toggle_button_), "pill-loading");
        adw_button_content_set_icon_name(toggle_content_,
                                         "media-playback-stop-symbolic");
        adw_button_content_set_label(toggle_content_, _("Cancel"));
      }
      g_autofree gchar* formatted = g_strdup_printf(
          _("%s in %s"), _(action_label(settings_.power_action()).data()),
          format_duration(rem).c_str());
      set_hero_if_changed(formatted != nullptr ? formatted : "");
      break;
    }

    case MonitorState::WarningPopup: {
      int rem = state_machine_.warning_remaining_sec();
      if (state_changed) {
        acquire_sleep_inhibit();
        gtk_widget_set_visible(GTK_WIDGET(progress_bar_), TRUE);
        start_smooth_countdown(std::max(1, rem));
        gtk_widget_add_css_class(GTK_WIDGET(hero_label_), "hero-warning");
        gtk_widget_add_css_class(GTK_WIDGET(toggle_button_), "pill-loading");
        adw_button_content_set_icon_name(toggle_content_,
                                         "media-playback-stop-symbolic");
        adw_button_content_set_label(toggle_content_, _("Cancel"));
      }
      g_autofree gchar* formatted = g_strdup_printf(
          _("%s in %s"), _(action_gerund(settings_.power_action()).data()),
          format_duration(rem).c_str());
      set_hero_if_changed(formatted != nullptr ? formatted : "");
      break;
    }
  }

  has_rendered_state_ = true;
  last_visual_state_ = st;
}

void MainWindow::show_toast(const std::string& message, guint timeout_sec) {
  AdwToast* toast = adw_toast_new(message.c_str());
  adw_toast_set_timeout(toast, timeout_sec);
  adw_toast_overlay_add_toast(toast_overlay_, toast);
}

void MainWindow::check_action_compatibility(PowerAction action,
                                            bool acquire_inhibit_after) {
  const uint64_t seq = ++capability_check_seq_;
  if (cached_.test_run) {
    checking_capability_ = false;
    if (acquire_inhibit_after && is_armed()) {
      acquire_sleep_inhibit();
    }
    return;
  }

  if (acquire_inhibit_after) {
    checking_capability_ = true;
  }

  std::weak_ptr<bool> guard = alive_;
  power_controller_.check_capability(
      action, [this, guard, seq, acquire_inhibit_after](
                  const CapabilityResult& res) {
        if (guard.expired() || seq != capability_check_seq_) {
          return;
        }
        if (acquire_inhibit_after) {
          checking_capability_ = false;
        }
        if (res.capability != PowerCapability::Yes && !res.message.empty()) {
          show_toast(res.message, 5);
        }
        if (acquire_inhibit_after && is_armed()) {
          acquire_sleep_inhibit();
        }
      });
}

void MainWindow::show_quit_confirmation() {
  if (quit_dialog_open_) {
    return;
  }
  quit_dialog_open_ = true;

  AdwAlertDialog* dialog = ADW_ALERT_DIALOG(adw_alert_dialog_new(
      _("Quit Lull?"),
      _("Lull is currently active and watching system activity. Quitting will "
        "cancel the scheduled power action.")));
  adw_alert_dialog_add_response(dialog, "stay", _("Keep Running"));
  adw_alert_dialog_add_response(dialog, "quit", _("Quit"));
  adw_alert_dialog_set_response_appearance(dialog, "quit",
                                           ADW_RESPONSE_DESTRUCTIVE);
  adw_alert_dialog_set_default_response(dialog, "stay");
  adw_alert_dialog_set_close_response(dialog, "stay");

  g_signal_connect(dialog, "response", G_CALLBACK(on_quit_confirm_response),
                   this);
  adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(window_));
}

void MainWindow::open_warning_popup(int remaining_sec) {
  close_warning_popup();

  const char* act_label = _(action_label(settings_.power_action()).data());
  const char* act_gerund = _(action_gerund(settings_.power_action()).data());

  g_autofree gchar* heading =
      g_strdup_printf(_("%s in %ds"), act_gerund, remaining_sec);
  g_autofree gchar* body =
      settings_.watch_disk()
          ? g_strdup(_("Network and disk activity stayed below your "
                       "thresholds. Click Cancel to keep the computer running."))
          : g_strdup_printf(
                _("Network activity stayed below %d %s. Click Cancel to keep "
                  "the computer running."),
                settings_.threshold_value(),
                _(unit_label(settings_.threshold_unit()).data()));

  warning_dialog_ = ADW_ALERT_DIALOG(adw_alert_dialog_new(heading, body));
  adw_alert_dialog_add_response(warning_dialog_, "cancel", _("Cancel"));

  g_autofree gchar* proceed_label = g_strdup_printf(_("%s Now"), act_label);
  adw_alert_dialog_add_response(warning_dialog_, "proceed", proceed_label);
  adw_alert_dialog_set_response_appearance(warning_dialog_, "proceed",
                                           ADW_RESPONSE_DESTRUCTIVE);
  adw_alert_dialog_set_default_response(warning_dialog_, "cancel");
  adw_alert_dialog_set_close_response(warning_dialog_, "cancel");

  g_signal_connect(warning_dialog_, "response", G_CALLBACK(on_warning_response),
                   this);

  // Avoid calling gtk_window_present() here: on Wayland, presenting an unfocused
  // window causes Mutter to show a generic "Lull is ready" banner instead of
  // our urgent notification with a Cancel button.
  adw_dialog_present(ADW_DIALOG(warning_dialog_), GTK_WIDGET(window_));
  send_warning_notification(remaining_sec);
}

void MainWindow::update_warning_popup(int remaining_sec) {
  if (warning_dialog_ != nullptr) {
    g_autofree gchar* heading = g_strdup_printf(
        _("%s in %ds"), _(action_gerund(settings_.power_action()).data()),
        remaining_sec);
    adw_alert_dialog_set_heading(warning_dialog_, heading);
  }
}

void MainWindow::close_warning_popup() {
  if (warning_dialog_ != nullptr) {
    AdwAlertDialog* dlg = warning_dialog_;
    warning_dialog_ = nullptr;
    suppressing_warning_response_ = true;
    adw_dialog_force_close(ADW_DIALOG(dlg));
    suppressing_warning_response_ = false;
  }
}

// GNOME Shell silently drops org.gtk.Notifications calls unless the app's
// .desktop file is installed (or exported via Flatpak). Detect that up front so
// uninstalled builds fall back to org.freedesktop.Notifications instead.
bool MainWindow::can_use_gnotification() const {
  if (std::filesystem::exists("/.flatpak-info")) {
    return true;
  }
  GDesktopAppInfo* info = g_desktop_app_info_new("io.github.yuriireal.Lull.desktop");
  if (info != nullptr) {
    g_object_unref(info);
    return true;
  }
  return false;
}

void MainWindow::ensure_fdo_notification_subscription() {
  if (session_bus_ == nullptr) {
    GError* err = nullptr;
    session_bus_ = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &err);
    if (err != nullptr) {
      g_error_free(err);
      session_bus_ = nullptr;
      return;
    }
  }
  if (fdo_signal_sub_id_ == 0 && session_bus_ != nullptr) {
    fdo_signal_sub_id_ = g_dbus_connection_signal_subscribe(
        session_bus_, "org.freedesktop.Notifications",
        "org.freedesktop.Notifications", "ActionInvoked",
        "/org/freedesktop/Notifications", nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        on_fdo_action_invoked, this, nullptr);
  }
}

void MainWindow::cleanup_fdo_notification_subscription() {
  if (session_bus_ != nullptr) {
    if (fdo_signal_sub_id_ != 0) {
      g_dbus_connection_signal_unsubscribe(session_bus_, fdo_signal_sub_id_);
      fdo_signal_sub_id_ = 0;
    }
    g_object_unref(session_bus_);
    session_bus_ = nullptr;
  }
}

void MainWindow::send_warning_notification(int remaining_sec) {
  g_autofree gchar* title = g_strdup_printf(
      _("Lull — %s in %d seconds"),
      _(action_gerund(cached_.power_action).data()), remaining_sec);
  g_autofree gchar* body =
      cached_.watch_disk
          ? g_strdup(_("Network and disk activity dropped below your "
                       "thresholds."))
          : g_strdup_printf(_("Network activity dropped below %d %s."),
                            cached_.threshold_value,
                            _(unit_label(cached_.threshold_unit).data()));

  if (can_use_gnotification()) {
    GNotification* notif = g_notification_new(title);
    g_notification_set_body(notif, body);
    g_notification_set_priority(notif, G_NOTIFICATION_PRIORITY_URGENT);
    g_notification_add_button(notif, _("Cancel"), "app.cancel-action");

    g_application_send_notification(G_APPLICATION(app_), kNotificationId,
                                    notif);
    g_object_unref(notif);
    return;
  }

  // Fallback for uninstalled runs (where GNOME Shell drops org.gtk.Notifications
  // if the .desktop file is not installed): use org.freedesktop.Notifications.
  ensure_fdo_notification_subscription();
  if (session_bus_ == nullptr) {
    return;
  }

  GVariantBuilder actions_builder;
  g_variant_builder_init(&actions_builder, G_VARIANT_TYPE("as"));
  g_variant_builder_add(&actions_builder, "s", "default");
  g_variant_builder_add(&actions_builder, "s", _("Show Lull"));
  g_variant_builder_add(&actions_builder, "s", "cancel");
  g_variant_builder_add(&actions_builder, "s", _("Cancel"));

  GVariantBuilder hints_builder;
  g_variant_builder_init(&hints_builder, G_VARIANT_TYPE("a{sv}"));
  // Urgency 2 = Critical/Urgent so the banner stays visible on screen.
  g_variant_builder_add(&hints_builder, "{sv}", "urgency",
                        g_variant_new_byte(2));

  GVariant* params = g_variant_new(
      "(susssasa{sv}i)", "Lull", static_cast<guint32>(fdo_notif_id_),
      icon_for_action(cached_.power_action), title, body, &actions_builder,
      &hints_builder, static_cast<gint32>(std::max(1, remaining_sec) * 1000));

  auto* guard = new std::pair<MainWindow*, std::weak_ptr<bool>>(this, alive_);
  g_dbus_connection_call(session_bus_, "org.freedesktop.Notifications",
                         "/org/freedesktop/Notifications",
                         "org.freedesktop.Notifications", "Notify", params,
                         G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, -1,
                         nullptr, on_fdo_notify_finished, guard);
}

void MainWindow::withdraw_warning_notification() {
  g_application_withdraw_notification(G_APPLICATION(app_), kNotificationId);
  if (fdo_notif_id_ != 0 && session_bus_ != nullptr) {
    guint32 id = static_cast<guint32>(fdo_notif_id_);
    fdo_notif_id_ = 0;
    g_dbus_connection_call(session_bus_, "org.freedesktop.Notifications",
                           "/org/freedesktop/Notifications",
                           "org.freedesktop.Notifications", "CloseNotification",
                           g_variant_new("(u)", id), nullptr,
                           G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr,
                           nullptr);
  }
}

void MainWindow::on_fdo_notify_finished(GObject* source_object,
                                        GAsyncResult* res,
                                        gpointer user_data) {
  std::unique_ptr<std::pair<MainWindow*, std::weak_ptr<bool>>> guard(
      static_cast<std::pair<MainWindow*, std::weak_ptr<bool>>*>(user_data));
  GError* err = nullptr;
  GVariant* reply = g_dbus_connection_call_finish(
      G_DBUS_CONNECTION(source_object), res, &err);
  if (err != nullptr) {
    g_error_free(err);
    return;
  }
  if (reply != nullptr) {
    guint32 id = 0;
    g_variant_get(reply, "(u)", &id);
    g_variant_unref(reply);
    if (!guard->second.expired()) {
      guard->first->fdo_notif_id_ = id;
    }
  }
}

void MainWindow::on_fdo_action_invoked(GDBusConnection* /*connection*/,
                                       const gchar* /*sender_name*/,
                                       const gchar* /*object_path*/,
                                       const gchar* /*interface_name*/,
                                       const gchar* /*signal_name*/,
                                       GVariant* parameters,
                                       gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  guint32 id = 0;
  const gchar* action_key = nullptr;
  g_variant_get(parameters, "(u&s)", &id, &action_key);
  if (id == 0 || id != self->fdo_notif_id_ || action_key == nullptr) {
    return;
  }

  std::string_view key(action_key);
  if (key == "cancel") {
    self->cancel_active_warning();
  } else if (key == "default") {
    self->present();
  }
}

void MainWindow::start_smooth_countdown(int total_seconds) {
  stop_smooth_countdown();
  countdown_start_us_ = g_get_monotonic_time();
  countdown_total_sec_ = static_cast<double>(std::max(1, total_seconds));
  last_countdown_rem_ = total_seconds;
  set_progress_fraction(1.0);
  progress_tick_id_ = gtk_widget_add_tick_callback(
      GTK_WIDGET(progress_bar_), on_progress_tick, this, nullptr);
}

void MainWindow::stop_smooth_countdown() {
  if (progress_tick_id_ != 0 && progress_bar_ != nullptr) {
    gtk_widget_remove_tick_callback(GTK_WIDGET(progress_bar_),
                                    progress_tick_id_);
    progress_tick_id_ = 0;
  }
  last_countdown_rem_ = -1;
}

void MainWindow::set_progress_fraction(double fraction) {
  fraction = std::clamp(fraction, 0.0, 1.0);
  // Skip sub-pixel repaints (~1px on the 200px+ pill) while always painting
  // exact 0.0 and 1.0 endpoints.
  const bool is_endpoint = (fraction == 0.0 || fraction == 1.0);
  if (last_bar_fraction_ < 0.0 ||
      std::fabs(fraction - last_bar_fraction_) >= 0.0025 ||
      (is_endpoint && fraction != last_bar_fraction_)) {
    last_bar_fraction_ = fraction;
    gtk_progress_bar_set_fraction(progress_bar_, fraction);
  }
}

void MainWindow::ensure_timer_running() {
  if (timer_id_ == 0) {
    monitor_.reset();
    disk_monitor_.reset();
    last_sample_time_us_ = g_get_monotonic_time();
    monitor_.sample_bytes_per_sec(cached_.traffic_direction,
                                  cached_.network_interface, 1.0);
    if (cached_.watch_disk) {
      disk_monitor_.sample_bytes_per_sec(cached_.disk_direction,
                                         cached_.disk_device, 1.0);
    }
    timer_id_ = g_timeout_add_seconds(1, on_timer_tick, this);
  }
}

void MainWindow::stop_timer() {
  if (timer_id_ != 0) {
    g_source_remove(timer_id_);
    timer_id_ = 0;
  }
}

void MainWindow::execute_power_action() {
  const PowerAction action = cached_.power_action;
  const bool test_run = cached_.test_run;
  // Always release our sleep inhibitor BEFORE dispatching Sleep/ShutDown/Restart.
  release_sleep_inhibit();
  state_machine_.disarm();
  close_warning_popup();
  withdraw_warning_notification();
  update_ui_for_state(last_speed_bps_, last_disk_bps_);

  std::weak_ptr<bool> guard = alive_;
  power_controller_.execute(
      action, test_run, [this, guard](const PowerResult& res) {
        if (!guard.expired()) {
          show_toast(res.message);
        }
      });
}

gboolean MainWindow::on_timer_tick(gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);

  gint64 now_us = g_get_monotonic_time();
  gint64 elapsed_us = now_us - self->last_sample_time_us_;
  double elapsed_sec = static_cast<double>(elapsed_us) / 1'000'000.0;
  self->last_sample_time_us_ = now_us;
  // Guard against near-zero intervals right after timer restart distorting rates.
  if (elapsed_sec <= 0.05) {
    elapsed_sec = 1.0;
    elapsed_us = 1'000'000;
  }

  const auto& c = self->cached_;
  auto sampled = self->monitor_.sample_bytes_per_sec(
      c.traffic_direction, c.network_interface, elapsed_sec);
  if (sampled.has_value()) {
    self->last_speed_bps_ = *sampled;
  }

  if (c.watch_disk) {
    auto disk_sampled = self->disk_monitor_.sample_bytes_per_sec(
        c.disk_direction, c.disk_device, elapsed_sec);
    if (disk_sampled.has_value()) {
      self->last_disk_bps_ = *disk_sampled;
    }
  } else {
    self->last_disk_bps_ = 0.0;
  }

  MonitorConfig cfg{
      .threshold_bytes_per_sec = c.threshold_bps,
      .watch_disk = c.watch_disk,
      .disk_threshold_bytes_per_sec = c.disk_threshold_bps,
      .idle_duration_sec = c.idle_duration_sec,
      .warning_duration_sec = c.warning_duration_sec,
  };

  TickResult tick = self->state_machine_.tick(self->last_speed_bps_, cfg,
                                              self->last_disk_bps_);

  // If a brief 1-2s burst paused the countdown without resetting it, shift the
  // smooth pill bar anchor forward so it stays synchronized with the timer.
  if ((tick.state == MonitorState::CountingDown ||
       tick.state == MonitorState::WarningPopup) &&
      !tick.entered_warning) {
    int rem = (tick.state == MonitorState::CountingDown)
                  ? tick.idle_remaining_sec
                  : tick.warning_remaining_sec;
    if (self->last_countdown_rem_ >= 0 && rem == self->last_countdown_rem_) {
      self->countdown_start_us_ += elapsed_us;
    }
    self->last_countdown_rem_ = rem;
  }

  if (tick.entered_warning) {
    self->open_warning_popup(tick.warning_remaining_sec);
  } else if (tick.state == MonitorState::WarningPopup) {
    self->update_warning_popup(tick.warning_remaining_sec);
  }

  if (tick.exited_warning && !tick.should_trigger_action) {
    self->close_warning_popup();
    self->withdraw_warning_notification();
    self->show_toast(_("Activity resumed — countdown reset"));
  }

  if (tick.should_trigger_action) {
    self->execute_power_action();
    return G_SOURCE_CONTINUE;
  }

  self->update_ui_for_state(self->last_speed_bps_, self->last_disk_bps_);
  return G_SOURCE_CONTINUE;
}

gboolean MainWindow::on_progress_tick(GtkWidget* /*widget*/,
                                      GdkFrameClock* /*frame_clock*/,
                                      gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  double elapsed =
      static_cast<double>(g_get_monotonic_time() - self->countdown_start_us_) /
      1'000'000.0;
  double frac =
      std::clamp(1.0 - (elapsed / std::max(1.0, self->countdown_total_sec_)),
                 0.0, 1.0);
  self->set_progress_fraction(frac);
  return G_SOURCE_CONTINUE;
}

void MainWindow::on_window_map(GtkWidget* /*widget*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->ensure_timer_running();
}

void MainWindow::on_window_unmap(GtkWidget* /*widget*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  // Stop polling when paused and hidden for zero background wakeups, but keep
  // ticking when armed so monitoring continues while minimized.
  if (self->state_machine_.state() == MonitorState::Disarmed) {
    self->stop_timer();
  }
}

gboolean MainWindow::on_close_request(GtkWindow* /*window*/,
                                      gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  if (!self->is_armed() || self->allow_close_) {
    self->release_sleep_inhibit();
    return FALSE;  // Allow close
  }
  self->show_quit_confirmation();
  return TRUE;  // Block immediate close until user confirms
}

void MainWindow::start_monitoring() {
  if (state_machine_.state() == MonitorState::Disarmed) {
    ensure_timer_running();
    state_machine_.arm();
    // Run the pre-flight logind check before acquiring our own sleep inhibitor
    // so Lull's inhibitor doesn't cause CanSuspend to report "challenge".
    check_action_compatibility(cached_.power_action, true);
    update_ui_for_state(last_speed_bps_, last_disk_bps_);
  }
}

void MainWindow::toggle_monitoring() {
  if (state_machine_.state() == MonitorState::Disarmed) {
    start_monitoring();
  } else {
    ++capability_check_seq_;
    checking_capability_ = false;
    state_machine_.disarm();
    release_sleep_inhibit();
    close_warning_popup();
    withdraw_warning_notification();
    update_ui_for_state(last_speed_bps_, last_disk_bps_);
  }
}

void MainWindow::on_toggle_clicked(GtkButton* /*button*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->toggle_monitoring();
}

void MainWindow::on_action_selected(GObject* obj,
                                    GParamSpec* /*pspec*/,
                                    gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  if (self->updating_action_row_) {
    return;
  }
  guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
  const auto action = static_cast<PowerAction>(idx);
  self->settings_.set_power_action(action);
  if (!self->is_armed()) {
    self->check_action_compatibility(action, false);
  }
}

void MainWindow::on_rule_row_activated(AdwActionRow* /*row*/,
                                       gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->open_preferences();
}

void MainWindow::on_test_run_banner_clicked(AdwBanner* /*banner*/,
                                            gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->settings_.set_test_run(false);
}

void MainWindow::on_warning_response(AdwAlertDialog* /*dialog*/,
                                     const char* response,
                                     gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  if (self->suppressing_warning_response_) {
    return;
  }
  self->warning_dialog_ = nullptr;

  if (response != nullptr && std::string_view(response) == "proceed") {
    self->state_machine_.trigger_now();
    self->execute_power_action();
  } else {
    self->state_machine_.cancel_warning();
    self->release_sleep_inhibit();
    self->withdraw_warning_notification();
    self->update_ui_for_state(self->last_speed_bps_, self->last_disk_bps_);
    self->show_toast("Power action cancelled");
  }
}

void MainWindow::on_quit_confirm_response(AdwAlertDialog* /*dialog*/,
                                          const char* response,
                                          gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->quit_dialog_open_ = false;
  if (response != nullptr && std::string_view(response) == "quit") {
    self->allow_close_ = true;
    self->state_machine_.disarm();
    self->release_sleep_inhibit();
    self->close_warning_popup();
    self->withdraw_warning_notification();
    g_application_quit(G_APPLICATION(self->app_));
  }
}

}  // namespace lull
