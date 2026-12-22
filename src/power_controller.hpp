// SPDX-License-Identifier: GPL-3.0-or-later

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

/// Outcome of an asynchronous pre-flight Can* capability check.
struct CapabilityResult {
  PowerCapability capability = PowerCapability::Error;
  std::string message;
};

/// Dispatches system power actions (Suspend, PowerOff, Reboot) asynchronously
/// via systemd-logind over the system D-Bus.
class PowerController {
 public:
  using Callback = std::function<void(const PowerResult&)>;
  using CapabilityCallback = std::function<void(const CapabilityResult&)>;

  /// Executes @p action via org.freedesktop.login1.Manager, or simulates it
  /// synchronously without touching D-Bus when @p test_run is true.
  /// @p callback is invoked on the GLib main loop once the call completes;
  /// callers must guard against destruction while the D-Bus call is in flight.
  void execute(PowerAction action, bool test_run, Callback callback) const;

  /// Queries org.freedesktop.login1.Manager.CanSuspend/CanPowerOff/CanReboot
  /// asynchronously to warn before an unattended action fails or prompts.
  void check_capability(PowerAction action, CapabilityCallback callback) const;
};

}  // namespace lull
