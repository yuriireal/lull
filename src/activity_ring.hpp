// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "types.hpp"

#include <adwaita.h>

namespace lull {

/// Self-contained Cairo radial activity gauge supporting 1 circle (Network) or
/// 2 concentric circles (Network outer + Disk inner) with smooth frame-clock
/// easing and live Libadwaita theme/accent/high-contrast updates.
class ActivityRing {
 public:
  ActivityRing();
  ~ActivityRing();

  ActivityRing(const ActivityRing&) = delete;
  ActivityRing& operator=(const ActivityRing&) = delete;

  GtkWidget* widget() const { return GTK_WIDGET(area_); }

  /// Updates target fill levels and state colors. Skips frame-clock animation
  /// when @p animate is false (e.g., while the window is unmapped/minimized).
  void update(MonitorState state,
              bool watch_disk,
              double net_level,
              double disk_level,
              bool net_above,
              bool disk_above,
              bool animate);

  /// Forces an immediate Cairo repaint (e.g., when watch_disk toggles).
  void queue_draw();

  /// Stops any active frame-clock interpolation callback.
  void stop_animation();

 private:
  GdkRGBA compute_color(bool above_threshold) const;
  void ensure_animating();

  static gboolean on_tick(GtkWidget* widget,
                          GdkFrameClock* frame_clock,
                          gpointer user_data);
  static void on_draw(GtkDrawingArea* area,
                      cairo_t* cr,
                      int width,
                      int height,
                      gpointer user_data);
  static void on_style_changed(GObject* obj,
                               GParamSpec* pspec,
                               gpointer user_data);

  GtkDrawingArea* area_ = nullptr;
  guint tick_id_ = 0;
  gint64 last_frame_us_ = 0;

  MonitorState state_ = MonitorState::Disarmed;
  bool watch_disk_ = false;
  bool net_above_ = false;
  bool disk_above_ = false;

  double target_net_ = 0.0;
  double target_disk_ = 0.0;
  double display_net_ = 0.0;
  double display_disk_ = 0.0;
};

}  // namespace lull
