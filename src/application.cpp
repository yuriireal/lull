// SPDX-License-Identifier: GPL-3.0-or-later

#include "application.hpp"

#include <glib/gi18n.h>

#include <cstdio>

namespace lull {

LullApplication::LullApplication() {
  app_ = adw_application_new(kAppId, G_APPLICATION_HANDLES_COMMAND_LINE);

  const GOptionEntry cli_options[] = {
      {"start", 's', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, nullptr,
       N_("Start monitoring immediately on launch"), nullptr},
      {"action", 'a', G_OPTION_FLAG_NONE, G_OPTION_ARG_STRING, nullptr,
       N_("Set power action (sleep, shutdown, restart)"), "ACTION"},
      {"test-mode", 0, G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, nullptr,
       N_("Enable Test Mode on launch"), nullptr},
      {"version", 'v', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, nullptr,
       N_("Print version and exit"), nullptr},
      {nullptr, 0, G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, nullptr, nullptr,
       nullptr},
  };
  g_application_set_option_context_summary(
      G_APPLICATION(app_),
      _("Sleep, shut down, or restart when activity drops"));
  g_application_add_main_option_entries(G_APPLICATION(app_), cli_options);

  g_signal_connect(app_, "startup", G_CALLBACK(on_startup), this);
  g_signal_connect(app_, "activate", G_CALLBACK(on_activate), this);
  g_signal_connect(app_, "handle-local-options",
                   G_CALLBACK(on_handle_local_options), this);
  g_signal_connect(app_, "command-line", G_CALLBACK(on_command_line), this);
}

LullApplication::~LullApplication() {
  // Tear down MainWindow before Settings since MainWindow holds a reference to it.
  main_window_.reset();
  settings_.reset();
  if (app_ != nullptr) {
    g_object_unref(app_);
  }
}

int LullApplication::run(int argc, char* argv[]) {
  return g_application_run(G_APPLICATION(app_), argc, argv);
}

void LullApplication::on_startup(GApplication* app, gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  self->settings_ = std::make_unique<Settings>();

  // GTK4 automatically discovers icons bundled under /<app-id-path>/icons/ in
  // GResource, allowing the window and About dialog icon to load uninstalled.
  gtk_window_set_default_icon_name(kAppId);

  // Load bundled Libadwaita-compatible stylesheet from GResource.
  GtkCssProvider* provider = gtk_css_provider_new();
  gtk_css_provider_load_from_resource(provider, "/io/github/yuriireal/Lull/style.css");
  gtk_style_context_add_provider_for_display(
      gdk_display_get_default(), GTK_STYLE_PROVIDER(provider),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(provider);

  const GActionEntry actions[] = {
      {"preferences", on_preferences_action, nullptr, nullptr, nullptr, {}},
      {"toggle-monitoring", on_toggle_monitoring_action, nullptr, nullptr,
       nullptr, {}},
#if ADW_CHECK_VERSION(1, 8, 0)
      {"shortcuts", on_shortcuts_action, nullptr, nullptr, nullptr, {}},
#endif
      {"about", on_about_action, nullptr, nullptr, nullptr, {}},
      {"close", on_quit_action, nullptr, nullptr, nullptr, {}},
      {"quit", on_quit_action, nullptr, nullptr, nullptr, {}},
      // Invoked by the desktop GNotification "Cancel" button.
      {"cancel-action", on_cancel_action, nullptr, nullptr, nullptr, {}},
  };
  g_action_map_add_action_entries(G_ACTION_MAP(app), actions,
                                  G_N_ELEMENTS(actions), self);

  const char* prefs_accels[] = {"<Primary>comma", nullptr};
  const char* toggle_accels[] = {"<Primary>Return", "<Primary>KP_Enter",
                                 nullptr};
  const char* close_accels[] = {"<Primary>w", nullptr};
  const char* quit_accels[] = {"<Primary>q", nullptr};
  gtk_application_set_accels_for_action(GTK_APPLICATION(app), "app.preferences",
                                        prefs_accels);
  gtk_application_set_accels_for_action(GTK_APPLICATION(app),
                                        "app.toggle-monitoring", toggle_accels);
#if ADW_CHECK_VERSION(1, 8, 0)
  const char* shortcuts_accels[] = {"<Primary>question", nullptr};
  gtk_application_set_accels_for_action(GTK_APPLICATION(app), "app.shortcuts",
                                        shortcuts_accels);
#endif
  gtk_application_set_accels_for_action(GTK_APPLICATION(app), "app.close",
                                        close_accels);
  gtk_application_set_accels_for_action(GTK_APPLICATION(app), "app.quit",
                                        quit_accels);
}

void LullApplication::on_activate(GApplication* /*app*/, gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  if (!self->main_window_) {
    self->main_window_ =
        std::make_unique<MainWindow>(self->app_, *self->settings_);
  }
  self->main_window_->present();
}

gint LullApplication::on_handle_local_options(GApplication* /*app*/,
                                              GVariantDict* options,
                                              gpointer /*user_data*/) {
  if (g_variant_dict_contains(options, "version")) {
    std::printf("Lull %s\n", LULL_VERSION);
    return 0;
  }

  const gchar* action_str = nullptr;
  if (g_variant_dict_lookup(options, "action", "&s", &action_str)) {
    if (action_str == nullptr || !parse_action_strict(action_str).has_value()) {
      std::fprintf(stderr,
                   "Invalid --action '%s' (expected: sleep, shutdown, or "
                   "restart)\n",
                   action_str != nullptr ? action_str : "");
      return 2;
    }
  }

  return -1;  // Continue normal command-line dispatch
}

gint LullApplication::on_command_line(GApplication* app,
                                      GApplicationCommandLine* cmdline,
                                      gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  on_activate(app, user_data);

  GVariantDict* options = g_application_command_line_get_options_dict(cmdline);
  if (options != nullptr && self->settings_ && self->main_window_) {
    const gchar* action_str = nullptr;
    if (g_variant_dict_lookup(options, "action", "&s", &action_str) &&
        action_str != nullptr) {
      if (auto parsed = parse_action_strict(action_str)) {
        self->settings_->set_power_action(*parsed);
      }
    }

    if (g_variant_dict_contains(options, "test-mode")) {
      self->settings_->set_test_run(true);
    }

    if (g_variant_dict_contains(options, "start")) {
      self->main_window_->start_monitoring();
    }
  }

  return 0;
}

void LullApplication::on_preferences_action(GSimpleAction* /*action*/,
                                            GVariant* /*parameter*/,
                                            gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  if (self->main_window_) {
    self->main_window_->open_preferences();
  }
}

void LullApplication::on_toggle_monitoring_action(GSimpleAction* /*action*/,
                                                  GVariant* /*parameter*/,
                                                  gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  if (self->main_window_) {
    self->main_window_->toggle_monitoring();
  }
}

#if ADW_CHECK_VERSION(1, 8, 0)
void LullApplication::on_shortcuts_action(GSimpleAction* /*action*/,
                                          GVariant* /*parameter*/,
                                          gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  AdwDialog* dialog = adw_shortcuts_dialog_new();

  AdwShortcutsSection* monitor_sec =
      adw_shortcuts_section_new(_("Monitoring"));
  adw_shortcuts_section_add(
      monitor_sec,
      adw_shortcuts_item_new_from_action(_("Start / Stop Monitoring"),
                                         "app.toggle-monitoring"));
  adw_shortcuts_dialog_add(ADW_SHORTCUTS_DIALOG(dialog), monitor_sec);

  AdwShortcutsSection* general_sec = adw_shortcuts_section_new(_("General"));
  adw_shortcuts_section_add(
      general_sec, adw_shortcuts_item_new(_("Main Menu"), "F10"));
  adw_shortcuts_section_add(
      general_sec,
      adw_shortcuts_item_new_from_action(_("Preferences"), "app.preferences"));
  adw_shortcuts_section_add(
      general_sec,
      adw_shortcuts_item_new(_("Back from Preferences"), "Escape"));
  adw_shortcuts_section_add(
      general_sec, adw_shortcuts_item_new_from_action(_("Keyboard Shortcuts"),
                                                      "app.shortcuts"));
  adw_shortcuts_section_add(
      general_sec,
      adw_shortcuts_item_new_from_action(_("Close Window"), "app.close"));
  adw_shortcuts_section_add(
      general_sec, adw_shortcuts_item_new_from_action(_("Quit"), "app.quit"));
  adw_shortcuts_dialog_add(ADW_SHORTCUTS_DIALOG(dialog), general_sec);

  GtkWidget* parent =
      self->main_window_ ? GTK_WIDGET(self->main_window_->widget()) : nullptr;
  adw_dialog_present(dialog, parent);
}
#endif

void LullApplication::on_about_action(GSimpleAction* /*action*/,
                                      GVariant* /*parameter*/,
                                      gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  AdwDialog* about = adw_about_dialog_new();
  adw_about_dialog_set_application_name(ADW_ABOUT_DIALOG(about), "Lull");
  adw_about_dialog_set_application_icon(ADW_ABOUT_DIALOG(about), kAppId);
  adw_about_dialog_set_developer_name(ADW_ABOUT_DIALOG(about),
                                      "Yuri Fortaliza");
  adw_about_dialog_set_copyright(ADW_ABOUT_DIALOG(about),
                                 "© 2026 Yuri Fortaliza");
  adw_about_dialog_set_version(ADW_ABOUT_DIALOG(about), LULL_VERSION);
  adw_about_dialog_set_comments(
      ADW_ABOUT_DIALOG(about),
      _("Sleep, shut down, or restart when network and disk activity drop below "
        "a threshold."));
  adw_about_dialog_set_license_type(ADW_ABOUT_DIALOG(about),
                                    GTK_LICENSE_GPL_3_0);
  adw_about_dialog_set_website(ADW_ABOUT_DIALOG(about),
                               "https://github.com/yuriireal/lull");
  adw_about_dialog_set_issue_url(ADW_ABOUT_DIALOG(about),
                                 "https://github.com/yuriireal/lull/issues");
  const char* developers[] = {"Yuri Fortaliza", nullptr};
  adw_about_dialog_set_developers(ADW_ABOUT_DIALOG(about), developers);

  GtkWidget* parent =
      self->main_window_ ? GTK_WIDGET(self->main_window_->widget()) : nullptr;
  adw_dialog_present(about, parent);
}

void LullApplication::on_quit_action(GSimpleAction* /*action*/,
                                     GVariant* /*parameter*/,
                                     gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  if (self->main_window_) {
    self->main_window_->request_quit();
  } else {
    g_application_quit(G_APPLICATION(self->app_));
  }
}

void LullApplication::on_cancel_action(GSimpleAction* /*action*/,
                                       GVariant* /*parameter*/,
                                       gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  if (self->main_window_) {
    self->main_window_->cancel_active_warning();
  }
}

}  // namespace lull
