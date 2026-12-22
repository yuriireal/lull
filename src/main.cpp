// SPDX-License-Identifier: GPL-3.0-or-later

#include "application.hpp"

#include <glib/gi18n.h>

#include <clocale>
#include <cstdlib>

int main(int argc, char* argv[]) {
  std::setlocale(LC_ALL, "");
  bindtextdomain(GETTEXT_PACKAGE, LOCALEDIR);
  bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8");
  textdomain(GETTEXT_PACKAGE);

  // Default to Cairo software rendering to avoid GPU/Vulkan driver overhead
  // (~37 MB RSS and 5 fewer threads) for this compact utility window.
  // Respects user override if GSK_RENDERER is already set in the environment.
  setenv("GSK_RENDERER", "cairo", 0);

  lull::LullApplication app;
  return app.run(argc, argv);
}
