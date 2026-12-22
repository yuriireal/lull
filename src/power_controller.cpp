// SPDX-License-Identifier: GPL-3.0-or-later

#include "power_controller.hpp"

#include <gio/gio.h>
#include <glib/gi18n.h>

#include <memory>

namespace lull {

namespace {

const char* logind_method_name(PowerAction action) {
  switch (action) {
    case PowerAction::Sleep:
      return "Suspend";
    case PowerAction::ShutDown:
      return "PowerOff";
    case PowerAction::Restart:
      return "Reboot";
  }
  return "Suspend";
}

const char* logind_can_method_name(PowerAction action) {
  switch (action) {
    case PowerAction::Sleep:
      return "CanSuspend";
    case PowerAction::ShutDown:
      return "CanPowerOff";
    case PowerAction::Restart:
      return "CanReboot";
  }
  return "CanSuspend";
}

struct AsyncContext {
  PowerAction action;
  PowerController::Callback callback;
};

struct CapabilityContext {
  PowerAction action;
  PowerController::CapabilityCallback callback;
};

void on_can_call_finished(GObject* source_object,
                          GAsyncResult* res,
                          gpointer user_data) {
  std::unique_ptr<CapabilityContext> ctx(
      static_cast<CapabilityContext*>(user_data));
  auto* proxy = G_DBUS_PROXY(source_object);

  GError* err = nullptr;
  GVariant* reply = g_dbus_proxy_call_finish(proxy, res, &err);

  CapabilityResult result;
  if (err != nullptr || reply == nullptr) {
    result.capability = PowerCapability::Error;
    result.message = _("Unable to reach systemd-logind");
    if (err != nullptr) {
      g_error_free(err);
    }
  } else {
    const gchar* reply_str = nullptr;
    g_variant_get(reply, "(&s)", &reply_str);
    result.capability =
        capability_from_logind(reply_str != nullptr ? reply_str : "");
    if (result.capability != PowerCapability::Yes) {
      const char* label = _(action_label(ctx->action).data());
      g_autofree gchar* formatted = nullptr;
      switch (result.capability) {
        case PowerCapability::Challenge:
          formatted = g_strdup_printf(
              _("%s may require authentication while unattended"), label);
          break;
        case PowerCapability::No:
          formatted = g_strdup_printf(
              _("%s is blocked by system policy or an active inhibitor"),
              label);
          break;
        case PowerCapability::NotAvailable:
          formatted =
              g_strdup_printf(_("%s is not supported on this system"), label);
          break;
        case PowerCapability::Error:
        case PowerCapability::Yes:
          formatted =
              g_strdup_printf(_("Unable to verify %s availability"), label);
          break;
      }
      result.message = formatted != nullptr ? formatted : "";
    }
    g_variant_unref(reply);
  }

  if (ctx->callback) {
    ctx->callback(result);
  }
  g_object_unref(proxy);
}

void on_can_proxy_ready(GObject* /*source_object*/,
                        GAsyncResult* res,
                        gpointer user_data) {
  std::unique_ptr<CapabilityContext> ctx(
      static_cast<CapabilityContext*>(user_data));

  GError* err = nullptr;
  GDBusProxy* proxy = g_dbus_proxy_new_for_bus_finish(res, &err);
  if (err != nullptr || proxy == nullptr) {
    if (err != nullptr) {
      g_error_free(err);
    }
    if (ctx->callback) {
      ctx->callback(CapabilityResult{
          .capability = PowerCapability::Error,
          .message = _("Unable to reach systemd-logind"),
      });
    }
    return;
  }

  const PowerAction action = ctx->action;
  g_dbus_proxy_call(proxy, logind_can_method_name(action), nullptr,
                    G_DBUS_CALL_FLAGS_NONE, -1, nullptr, on_can_call_finished,
                    ctx.release());
}

void on_dbus_call_finished(GObject* source_object,
                           GAsyncResult* res,
                           gpointer user_data) {
  std::unique_ptr<AsyncContext> ctx(static_cast<AsyncContext*>(user_data));
  auto* proxy = G_DBUS_PROXY(source_object);

  GError* err = nullptr;
  GVariant* reply = g_dbus_proxy_call_finish(proxy, res, &err);
  if (reply != nullptr) {
    g_variant_unref(reply);
  }

  PowerResult result;
  if (err != nullptr) {
    result.ok = false;
    g_autofree gchar* formatted = g_strdup_printf(
        _("Failed to %s: %s"), _(action_label(ctx->action).data()),
        err->message);
    result.message = formatted != nullptr ? formatted : "";
    g_error_free(err);
  } else {
    result.ok = true;
    g_autofree gchar* formatted =
        g_strdup_printf(_("%s…"), _(action_gerund(ctx->action).data()));
    result.message = formatted != nullptr ? formatted : "";
  }

  if (ctx->callback) {
    ctx->callback(result);
  }
  // Ownership of proxy transfers here from on_proxy_ready().
  g_object_unref(proxy);
}

void on_proxy_ready(GObject* /*source_object*/,
                    GAsyncResult* res,
                    gpointer user_data) {
  std::unique_ptr<AsyncContext> ctx(static_cast<AsyncContext*>(user_data));

  GError* err = nullptr;
  GDBusProxy* proxy = g_dbus_proxy_new_for_bus_finish(res, &err);
  if (err != nullptr || proxy == nullptr) {
    std::string msg = _("Unable to reach systemd-logind");
    if (err != nullptr) {
      msg += ": ";
      msg += err->message;
      g_error_free(err);
    }
    if (ctx->callback) {
      ctx->callback(
          PowerResult{.ok = false, .was_test_run = false, .message = msg});
    }
    return;
  }

  // Pass interactive=true so polkit may prompt if another session is logged in.
  const PowerAction action = ctx->action;
  g_dbus_proxy_call(proxy, logind_method_name(action),
                    g_variant_new("(b)", TRUE), G_DBUS_CALL_FLAGS_NONE, -1,
                    nullptr, on_dbus_call_finished, ctx.release());
}

}  // namespace

void PowerController::execute(PowerAction action,
                              bool test_run,
                              Callback callback) const {
  if (test_run) {
    if (callback) {
      g_autofree gchar* formatted = g_strdup_printf(
          _("Test Mode: would %s now"), _(action_label(action).data()));
      callback(PowerResult{
          .ok = true,
          .was_test_run = true,
          .message = formatted != nullptr ? formatted : "",
      });
    }
    return;
  }

  // Create the proxy lazily and asynchronously so idle memory stays low and
  // the GTK main thread never blocks waiting on systemd-logind.
  auto* ctx = new AsyncContext{action, std::move(callback)};
  g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, nullptr,
                           "org.freedesktop.login1", "/org/freedesktop/login1",
                           "org.freedesktop.login1.Manager", nullptr,
                           on_proxy_ready, ctx);
}

void PowerController::check_capability(PowerAction action,
                                       CapabilityCallback callback) const {
  auto* ctx = new CapabilityContext{action, std::move(callback)};
  g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, nullptr,
                           "org.freedesktop.login1", "/org/freedesktop/login1",
                           "org.freedesktop.login1.Manager", nullptr,
                           on_can_proxy_ready, ctx);
}

}  // namespace lull
