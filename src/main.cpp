#include "application.hpp"

#include <cstdlib>

int main(int argc, char* argv[]) {
  // Default to Cairo software rendering to avoid GPU/Vulkan driver overhead
  // (~37 MB RSS and 5 fewer threads) for this compact utility window.
  // Respects user override if GSK_RENDERER is already set in the environment.
  setenv("GSK_RENDERER", "cairo", 0);

  lull::LullApplication app;
  return app.run(argc, argv);
}
