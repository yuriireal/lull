// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "settings.hpp"

#include <adwaita.h>

namespace lull {

/// Builds Lull's in-window Preferences page for pushing onto an AdwNavigationView.
/// Internal signal state is tied to the returned page via weak ref and freed
/// automatically once popped and finalized.
AdwNavigationPage* create_preferences_page(Settings& settings);

}  // namespace lull
