// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "disk_monitor.hpp"
#include "idle_state_machine.hpp"
#include "network_monitor.hpp"
#include "power_controller.hpp"
#include "settings.hpp"

#include <adwaita.h>

#include <cstdint>
#include <memory>
#include <string>

namespace lull {

/// Primary AdwApplicationWindow controller hosting live network/disk telemetry,
/// in-window Preferences navigation, sleep inhibition, warning popups/notifications,
/// and the 1-second polling loop.
class MainWindow {
 public:
  MainWindow(AdwApplication* app, Settings& settings);
  ~MainWindow();

  MainWindow(const MainWindow&) = delete;
  MainWindow& operator=(const MainWindow&) = delete;

  GtkWindow* widget() const { return GTK_WINDOW(window_); }

  /// Raises and presents the main window.
  void present();

  /// Pushes the in-window Preferences page onto the navigation stack (no-op if
  /// Preferences is already visible).
  void open_preferences();

  /// Arms monitoring if currently disarmed (no-op if already armed).
  void start_monitoring();

  /// Arms monitoring when disarmed, or disarms/cancels when active.
  void toggle_monitoring();

  /// Cancels an active warning countdown, closes the popup/notification, and
  /// disarms monitoring. Safe to call from desktop notification actions.
  void cancel_active_warning();

  /// Quits immediately if disarmed, or opens a confirmation dialog if active.
  void request_quit();

  /// Returns true while actively watching, counting down, or showing the warning.
  bool is_armed() const;

 private:
  void build_ui();
  GtkWidget* build_telemetry_card();
  GtkWidget* build_controls_list();
  GtkWidget* build_action_pill();
  void refresh_settings_display();
  void reload_cached_settings();
  void update_action_icon();
  void update_ui_for_state(double current_speed_bps, double current_disk_bps);
  void show_toast(const std::string& message, guint timeout_sec = 3);
  void check_action_compatibility(PowerAction action,
                                  bool acquire_inhibit_after);

  void acquire_sleep_inhibit();
  void release_sleep_inhibit();

  void open_warning_popup(int remaining_sec);
  void update_warning_popup(int remaining_sec);
  void close_warning_popup();
  void send_warning_notification(int remaining_sec);
  void withdraw_warning_notification();
  bool can_use_gnotification() const;
  void ensure_fdo_notification_subscription();
  void cleanup_fdo_notification_subscription();
  void show_quit_confirmation();

  void start_smooth_countdown(int total_seconds);
  void stop_smooth_countdown();
  void set_progress_fraction(double fraction);
  void ensure_timer_running();
  void stop_timer();

  void execute_power_action();

  static gboolean on_timer_tick(gpointer user_data);
  static gboolean on_progress_tick(GtkWidget* widget,
                                   GdkFrameClock* frame_clock,
                                   gpointer user_data);
  static void on_window_map(GtkWidget* widget, gpointer user_data);
  static void on_window_unmap(GtkWidget* widget, gpointer user_data);
  static gboolean on_close_request(GtkWindow* window, gpointer user_data);
  static void on_toggle_clicked(GtkButton* button, gpointer user_data);
  static void on_action_selected(GObject* obj,
                                 GParamSpec* pspec,
                                 gpointer user_data);
  static void on_rule_row_activated(AdwActionRow* row, gpointer user_data);
  static void on_test_run_banner_clicked(AdwBanner* banner, gpointer user_data);
  static void on_warning_response(AdwAlertDialog* dialog,
                                  const char* response,
                                  gpointer user_data);
  static void on_quit_confirm_response(AdwAlertDialog* dialog,
                                       const char* response,
                                       gpointer user_data);
  static void on_fdo_notify_finished(GObject* source_object,
                                     GAsyncResult* res,
                                     gpointer user_data);
  static void on_fdo_action_invoked(GDBusConnection* connection,
                                    const gchar* sender_name,
                                    const gchar* object_path,
                                    const gchar* interface_name,
                                    const gchar* signal_name,
                                    GVariant* parameters,
                                    gpointer user_data);

  /// Snapshot of GSettings values kept in memory so the 1-second tick loop
  /// performs zero GSettings lookups or string allocations in steady state.
  struct CachedSettings {
    PowerAction power_action = PowerAction::Sleep;
    TrafficDirection traffic_direction = TrafficDirection::Download;
    std::string network_interface = "auto";
    int threshold_value = 100;
    ThresholdUnit threshold_unit = ThresholdUnit::KBps;
    double threshold_bps = 100.0 * 1024.0;
    bool watch_disk = true;
    DiskDirection disk_direction = DiskDirection::Both;
    std::string disk_device = "auto";
    int disk_threshold_value = 5;
    ThresholdUnit disk_threshold_unit = ThresholdUnit::MBps;
    double disk_threshold_bps = 5.0 * 1024.0 * 1024.0;
    int idle_duration_sec = 30;
    int warning_duration_sec = 15;
    bool prevent_sleep = true;
    bool test_run = false;
  };

  AdwApplication* app_ = nullptr;
  Settings& settings_;
  CachedSettings cached_;
  /// Weakly captured by async D-Bus callbacks to guard against use-after-free
  /// if MainWindow is destroyed while a call is in flight.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  NetworkMonitor monitor_;
  DiskMonitor disk_monitor_;
  IdleStateMachine state_machine_;
  PowerController power_controller_;

  AdwApplicationWindow* window_ = nullptr;
  AdwToastOverlay* toast_overlay_ = nullptr;
  AdwNavigationView* nav_view_ = nullptr;
  AdwBanner* test_run_banner_ = nullptr;
  GtkLabel* hero_label_ = nullptr;
  GtkBox* net_metric_box_ = nullptr;
  GtkLabel* speed_label_ = nullptr;
  GtkBox* disk_telemetry_box_ = nullptr;
  GtkBox* disk_metric_box_ = nullptr;
  GtkLabel* disk_speed_label_ = nullptr;
  GtkProgressBar* progress_bar_ = nullptr;
  AdwComboRow* action_row_ = nullptr;
  GtkImage* action_icon_ = nullptr;
  AdwActionRow* rule_row_ = nullptr;
  GtkButton* toggle_button_ = nullptr;
  AdwButtonContent* toggle_content_ = nullptr;

  AdwAlertDialog* warning_dialog_ = nullptr;
  // Prevents programmatic adw_dialog_force_close() from triggering the cancel path.
  bool suppressing_warning_response_ = false;
  bool quit_dialog_open_ = false;
  bool allow_close_ = false;
  // Prevents external GSettings updates to action_row_ from writing back.
  bool updating_action_row_ = false;
  // Delays acquiring our own sleep inhibitor until a pre-flight Can* check
  // completes so Lull's own inhibitor does not trigger a false "challenge".
  bool checking_capability_ = false;
  uint64_t capability_check_seq_ = 0;

  guint inhibit_cookie_ = 0;
  guint fdo_notif_id_ = 0;
  guint fdo_signal_sub_id_ = 0;
  GDBusConnection* session_bus_ = nullptr;
  guint timer_id_ = 0;
  guint progress_tick_id_ = 0;
  gint64 countdown_start_us_ = 0;
  double countdown_total_sec_ = 1.0;
  int last_countdown_rem_ = -1;
  bool has_rendered_state_ = false;
  MonitorState last_visual_state_ = MonitorState::Disarmed;
  std::string last_hero_text_;
  std::string last_speed_text_;
  std::string last_disk_text_;
  bool last_net_above_ = false;
  bool last_disk_above_ = false;
  double last_bar_fraction_ = -1.0;
  gint64 last_sample_time_us_ = 0;
  double last_speed_bps_ = 0.0;
  double last_disk_bps_ = 0.0;
};

}  // namespace lull
