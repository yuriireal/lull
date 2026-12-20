#pragma once

#include "types.hpp"

#include <functional>
#include <string>

namespace lull {

/// Outcome of an asynchronous power action dispatch.
struct PowerResult {
  bool ok = false;
  bool was_test_run = false;
  std::string message;
};

/// Dispatches system power actions (Suspend, PowerOff, Reboot) asynchronously
/// via systemd-logind over the system D-Bus.
class PowerController {
 public:
  using Callback = std::function<void(const PowerResult&)>;

  /// Executes @p action via org.freedesktop.login1.Manager, or simulates it
  /// synchronously without touching D-Bus when @p test_run is true.
  /// @p callback is invoked on the GLib main loop once the call completes;
  /// callers must guard against destruction while the D-Bus call is in flight.
  void execute(PowerAction action, bool test_run, Callback callback) const;
};

}  // namespace lull
