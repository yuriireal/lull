// SPDX-License-Identifier: GPL-3.0-or-later

#include "notification_manager.hpp"

#include <gio/gdesktopappinfo.h>
#include <glib/gi18n.h>

#include <algorithm>
#include <filesystem>
#include <string_view>
#include <utility>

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

const char* notification_title_for_action(PowerAction action) {
  switch (action) {
    case PowerAction::Sleep:
      return _("Sleeping Soon");
    case PowerAction::ShutDown:
      return _("Shutting Down Soon");
    case PowerAction::Restart:
      return _("Restarting Soon");
  }
  return _("Sleeping Soon");
}
}  // namespace

NotificationManager::NotificationManager(AdwApplication* app,
                                         std::function<void()> on_cancel,
                                         std::function<void()> on_show)
    : app_(app),
      on_cancel_(std::move(on_cancel)),
      on_show_(std::move(on_show)) {}

NotificationManager::~NotificationManager() {
  withdraw_warning();
  cleanup_fdo_subscription();
}

// GNOME Shell silently drops org.gtk.Notifications calls unless the app's
// .desktop file is installed (or exported via Flatpak). Detect that up front so
// uninstalled builds fall back to org.freedesktop.Notifications instead.
bool NotificationManager::can_use_gnotification() const {
  if (std::filesystem::exists("/.flatpak-info")) {
    return true;
  }
  GDesktopAppInfo* info =
      g_desktop_app_info_new("io.github.yuriireal.Lull.desktop");
  if (info != nullptr) {
    g_object_unref(info);
    return true;
  }
  return false;
}

void NotificationManager::ensure_fdo_subscription() {
  if (session_bus_ == nullptr && app_ != nullptr) {
    // Reuse GApplication's existing session D-Bus connection to avoid a
    // blocking g_bus_get_sync() call.
    GDBusConnection* app_bus =
        g_application_get_dbus_connection(G_APPLICATION(app_));
    if (app_bus != nullptr) {
      session_bus_ = G_DBUS_CONNECTION(g_object_ref(app_bus));
      owns_session_bus_ref_ = true;
    } else {
      GError* err = nullptr;
      session_bus_ = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &err);
      if (err != nullptr) {
        g_error_free(err);
        session_bus_ = nullptr;
        return;
      }
      owns_session_bus_ref_ = true;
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

void NotificationManager::cleanup_fdo_subscription() {
  if (session_bus_ != nullptr) {
    if (fdo_signal_sub_id_ != 0) {
      g_dbus_connection_signal_unsubscribe(session_bus_, fdo_signal_sub_id_);
      fdo_signal_sub_id_ = 0;
    }
    if (owns_session_bus_ref_) {
      g_object_unref(session_bus_);
      owns_session_bus_ref_ = false;
    }
    session_bus_ = nullptr;
  }
}

void NotificationManager::send_warning(PowerAction action,
                                       int remaining_sec,
                                       bool watch_disk,
                                       int threshold_value,
                                       ThresholdUnit threshold_unit) {
  const char* title = notification_title_for_action(action);
  g_autofree gchar* body =
      watch_disk
          ? g_strdup(
                _("Network and disk activity dropped below your thresholds"))
          : g_strdup_printf(_("Network activity dropped below %d %s"),
                            threshold_value,
                            _(unit_label(threshold_unit).data()));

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

  ensure_fdo_subscription();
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
      icon_for_action(action), title, body, &actions_builder, &hints_builder,
      static_cast<gint32>(std::max(1, remaining_sec) * 1000));

  auto* guard =
      new std::pair<NotificationManager*, std::weak_ptr<bool>>(this, alive_);
  g_dbus_connection_call(session_bus_, "org.freedesktop.Notifications",
                         "/org/freedesktop/Notifications",
                         "org.freedesktop.Notifications", "Notify", params,
                         G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, -1,
                         nullptr, on_fdo_notify_finished, guard);
}

void NotificationManager::withdraw_warning() {
  if (app_ != nullptr && g_application_get_is_registered(G_APPLICATION(app_))) {
    g_application_withdraw_notification(G_APPLICATION(app_), kNotificationId);
  }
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

void NotificationManager::on_fdo_notify_finished(GObject* source_object,
                                                 GAsyncResult* res,
                                                 gpointer user_data) {
  std::unique_ptr<std::pair<NotificationManager*, std::weak_ptr<bool>>> guard(
      static_cast<std::pair<NotificationManager*, std::weak_ptr<bool>>*>(
          user_data));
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

void NotificationManager::on_fdo_action_invoked(GDBusConnection* /*connection*/,
                                                const gchar* /*sender_name*/,
                                                const gchar* /*object_path*/,
                                                const gchar* /*interface_name*/,
                                                const gchar* /*signal_name*/,
                                                GVariant* parameters,
                                                gpointer user_data) {
  auto* self = static_cast<NotificationManager*>(user_data);
  guint32 id = 0;
  const gchar* action_key = nullptr;
  g_variant_get(parameters, "(u&s)", &id, &action_key);
  if (id == 0 || id != self->fdo_notif_id_ || action_key == nullptr) {
    return;
  }

  std::string_view key(action_key);
  if (key == "cancel") {
    if (self->on_cancel_) self->on_cancel_();
  } else if (key == "default") {
    if (self->on_show_) self->on_show_();
  }
}

}  // namespace lull
