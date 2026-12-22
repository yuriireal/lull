// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "types.hpp"

#include <adwaita.h>

#include <functional>
#include <memory>

namespace lull {

/// Sends and withdraws Lull's urgent power-action warning desktop notification.
/// Uses GNotification for installed/Flatpak runs and falls back to
/// org.freedesktop.Notifications over the session D-Bus for uninstalled builds.
class NotificationManager {
 public:
  NotificationManager(AdwApplication* app,
                      std::function<void()> on_cancel,
                      std::function<void()> on_show);
  ~NotificationManager();

  NotificationManager(const NotificationManager&) = delete;
  NotificationManager& operator=(const NotificationManager&) = delete;

  void send_warning(PowerAction action,
                    int remaining_sec,
                    bool watch_disk,
                    int threshold_value,
                    ThresholdUnit threshold_unit);

  void withdraw_warning();

 private:
  bool can_use_gnotification() const;
  void ensure_fdo_subscription();
  void cleanup_fdo_subscription();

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

  AdwApplication* app_ = nullptr;
  std::function<void()> on_cancel_;
  std::function<void()> on_show_;
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

  guint fdo_notif_id_ = 0;
  guint fdo_signal_sub_id_ = 0;
  GDBusConnection* session_bus_ = nullptr;
  bool owns_session_bus_ref_ = false;
};

}  // namespace lull
