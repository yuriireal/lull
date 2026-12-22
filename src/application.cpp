#include "application.hpp"

namespace lull {

LullApplication::LullApplication() {
  app_ = adw_application_new(kAppId, G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app_, "startup", G_CALLBACK(on_startup), this);
  g_signal_connect(app_, "activate", G_CALLBACK(on_activate), this);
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
      {"about", on_about_action, nullptr, nullptr, nullptr, {}},
      {"quit", on_quit_action, nullptr, nullptr, nullptr, {}},
      // Invoked by the desktop GNotification "Cancel" button.
      {"cancel-action", on_cancel_action, nullptr, nullptr, nullptr, {}},
  };
  g_action_map_add_action_entries(G_ACTION_MAP(app), actions,
                                  G_N_ELEMENTS(actions), self);

  const char* prefs_accels[] = {"<Primary>comma", nullptr};
  const char* quit_accels[] = {"<Primary>q", nullptr};
  gtk_application_set_accels_for_action(GTK_APPLICATION(app), "app.preferences",
                                        prefs_accels);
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

void LullApplication::on_preferences_action(GSimpleAction* /*action*/,
                                            GVariant* /*parameter*/,
                                            gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  if (self->main_window_) {
    self->main_window_->open_preferences();
  }
}

void LullApplication::on_about_action(GSimpleAction* /*action*/,
                                      GVariant* /*parameter*/,
                                      gpointer user_data) {
  auto* self = static_cast<LullApplication*>(user_data);
  AdwDialog* about = adw_about_dialog_new();
  adw_about_dialog_set_application_name(ADW_ABOUT_DIALOG(about), "Lull");
  adw_about_dialog_set_application_icon(ADW_ABOUT_DIALOG(about), kAppId);
  adw_about_dialog_set_developer_name(ADW_ABOUT_DIALOG(about),
                                      "Yuri Fortaliza");
  adw_about_dialog_set_version(ADW_ABOUT_DIALOG(about), LULL_VERSION);
  adw_about_dialog_set_comments(
      ADW_ABOUT_DIALOG(about),
      "Sleep, shut down, or restart when network and disk activity drop below "
      "a threshold.");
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
