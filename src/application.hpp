// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "main_window.hpp"
#include "settings.hpp"

#include <adwaita.h>

#include <memory>

namespace lull {

/// Top-level AdwApplication owner managing global actions, CSS, and MainWindow.
class LullApplication {
 public:
  static constexpr const char* kAppId = "io.github.yuriireal.Lull";

  LullApplication();
  ~LullApplication();

  /// Enters the GLib/GTK main loop and returns the process exit status.
  int run(int argc, char* argv[]);

 private:
  static void on_startup(GApplication* app, gpointer user_data);
  static void on_activate(GApplication* app, gpointer user_data);
  static gint on_handle_local_options(GApplication* app,
                                      GVariantDict* options,
                                      gpointer user_data);
  static gint on_command_line(GApplication* app,
                              GApplicationCommandLine* cmdline,
                              gpointer user_data);

  static void on_preferences_action(GSimpleAction* action,
                                    GVariant* parameter,
                                    gpointer user_data);
  static void on_toggle_monitoring_action(GSimpleAction* action,
                                          GVariant* parameter,
                                          gpointer user_data);
#if ADW_CHECK_VERSION(1, 8, 0)
  static void on_shortcuts_action(GSimpleAction* action,
                                  GVariant* parameter,
                                  gpointer user_data);
#endif
  static void on_about_action(GSimpleAction* action,
                              GVariant* parameter,
                              gpointer user_data);
  static void on_quit_action(GSimpleAction* action,
                             GVariant* parameter,
                             gpointer user_data);
  static void on_cancel_action(GSimpleAction* action,
                               GVariant* parameter,
                               gpointer user_data);

  AdwApplication* app_ = nullptr;
  std::unique_ptr<Settings> settings_;
  std::unique_ptr<MainWindow> main_window_;
};

}  // namespace lull
