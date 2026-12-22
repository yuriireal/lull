// SPDX-License-Identifier: GPL-3.0-or-later

#include "activity_ring.hpp"

#include <algorithm>
#include <cmath>

namespace lull {

ActivityRing::ActivityRing() {
  area_ = GTK_DRAWING_AREA(gtk_drawing_area_new());
  gtk_drawing_area_set_content_width(area_, 264);
  gtk_drawing_area_set_content_height(area_, 264);
  gtk_drawing_area_set_draw_func(area_, on_draw, this, nullptr);

  AdwStyleManager* style_mgr = adw_style_manager_get_default();
  g_signal_connect(style_mgr, "notify::dark", G_CALLBACK(on_style_changed),
                   this);
  g_signal_connect(style_mgr, "notify::high-contrast",
                   G_CALLBACK(on_style_changed), this);
#if ADW_CHECK_VERSION(1, 6, 0)
  g_signal_connect(style_mgr, "notify::accent-color",
                   G_CALLBACK(on_style_changed), this);
#endif
}

ActivityRing::~ActivityRing() {
  g_signal_handlers_disconnect_by_data(adw_style_manager_get_default(), this);
  stop_animation();
}

void ActivityRing::update(MonitorState state,
                          bool watch_disk,
                          double net_level,
                          double disk_level,
                          bool net_above,
                          bool disk_above,
                          bool animate) {
  const bool visual_changed =
      (state != state_) || (watch_disk != watch_disk_) ||
      (net_above != net_above_) || (disk_above != disk_above_);

  state_ = state;
  watch_disk_ = watch_disk;
  net_above_ = net_above;
  disk_above_ = disk_above;
  target_net_ = std::clamp(net_level, 0.0, 1.0);
  target_disk_ = watch_disk ? std::clamp(disk_level, 0.0, 1.0) : 0.0;

  if (!animate || !gtk_widget_get_mapped(GTK_WIDGET(area_))) {
    stop_animation();
    display_net_ = target_net_;
    display_disk_ = target_disk_;
    return;
  }

  ensure_animating();
  if (visual_changed) {
    queue_draw();
  }
}

void ActivityRing::queue_draw() {
  if (area_ != nullptr) {
    gtk_widget_queue_draw(GTK_WIDGET(area_));
  }
}

void ActivityRing::stop_animation() {
  if (tick_id_ != 0 && area_ != nullptr) {
    gtk_widget_remove_tick_callback(GTK_WIDGET(area_), tick_id_);
    tick_id_ = 0;
  }
}

GdkRGBA ActivityRing::compute_color(bool above_threshold) const {
  GdkRGBA fg{1.0f, 1.0f, 1.0f, 1.0f};
  if (area_ != nullptr) {
    gtk_widget_get_color(GTK_WIDGET(area_), &fg);
  }

  AdwStyleManager* style_mgr = adw_style_manager_get_default();
  const bool dark = adw_style_manager_get_dark(style_mgr) != FALSE;
  const bool hc = adw_style_manager_get_high_contrast(style_mgr) != FALSE;

  GdkRGBA accent{0.208f, 0.518f, 0.894f, 1.0f};
#if ADW_CHECK_VERSION(1, 6, 0)
  adw_accent_color_to_rgba(adw_style_manager_get_accent_color(style_mgr),
                           &accent);
#endif

  // Semantic state colors aligned with Libadwaita light/dark palettes.
  const GdkRGBA green = dark ? GdkRGBA{0.341f, 0.890f, 0.537f, 1.0f}
                             : GdkRGBA{0.180f, 0.761f, 0.494f, 1.0f};
  const GdkRGBA amber = dark ? GdkRGBA{0.961f, 0.761f, 0.067f, 1.0f}
                             : GdkRGBA{0.898f, 0.647f, 0.039f, 1.0f};
  const GdkRGBA idle_dim{fg.red, fg.green, fg.blue, hc ? 0.55f : 0.34f};

  switch (state_) {
    case MonitorState::Disarmed:
    case MonitorState::Triggered:
      return accent;
    case MonitorState::MonitoringActive:
      return above_threshold ? green : idle_dim;
    case MonitorState::CountingDown:
    case MonitorState::WarningPopup:
      return above_threshold ? green : amber;
  }
  return accent;
}

void ActivityRing::ensure_animating() {
  if (area_ == nullptr) {
    return;
  }
  const bool needs_anim =
      std::fabs(target_net_ - display_net_) > 0.002 ||
      std::fabs(target_disk_ - display_disk_) > 0.002;
  if (!needs_anim) {
    return;
  }
  if (tick_id_ == 0) {
    last_frame_us_ = g_get_monotonic_time();
    tick_id_ =
        gtk_widget_add_tick_callback(GTK_WIDGET(area_), on_tick, this, nullptr);
  }
}

gboolean ActivityRing::on_tick(GtkWidget* widget,
                               GdkFrameClock* /*frame_clock*/,
                               gpointer user_data) {
  auto* self = static_cast<ActivityRing*>(user_data);
  const gint64 now_us = g_get_monotonic_time();
  double dt =
      static_cast<double>(now_us - self->last_frame_us_) / 1'000'000.0;
  self->last_frame_us_ = now_us;
  dt = std::clamp(dt, 0.0, 0.1);

  // Exponential smoothing (~120ms time constant) so rings glide naturally
  // between 1-second samples and stop ticking once settled.
  const double alpha = 1.0 - std::exp(-dt / 0.12);
  self->display_net_ += (self->target_net_ - self->display_net_) * alpha;
  self->display_disk_ += (self->target_disk_ - self->display_disk_) * alpha;

  const bool settled =
      std::fabs(self->target_net_ - self->display_net_) <= 0.002 &&
      std::fabs(self->target_disk_ - self->display_disk_) <= 0.002;
  if (settled) {
    self->display_net_ = self->target_net_;
    self->display_disk_ = self->target_disk_;
  }

  gtk_widget_queue_draw(widget);
  if (settled) {
    self->tick_id_ = 0;
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

void ActivityRing::on_draw(GtkDrawingArea* area,
                           cairo_t* cr,
                           int width,
                           int height,
                           gpointer user_data) {
  auto* self = static_cast<ActivityRing*>(user_data);
  const double cx = width / 2.0;
  const double cy = height / 2.0;
  const double min_dim = static_cast<double>(std::min(width, height));

  GdkRGBA fg{};
  gtk_widget_get_color(GTK_WIDGET(area), &fg);

  AdwStyleManager* style_mgr = adw_style_manager_get_default();
  const bool hc = adw_style_manager_get_high_contrast(style_mgr) != FALSE;
  const GdkRGBA track{fg.red, fg.green, fg.blue, hc ? 0.28f : 0.12f};

  constexpr double kStartAngle = -M_PI / 2.0;
  constexpr double kFullCircle = 2.0 * M_PI;
  constexpr double kThresholdAngle = kStartAngle + 0.35 * kFullCircle;

  const auto draw_ring = [&](double radius, double stroke, double level,
                             const GdkRGBA& color) {
    // Background track
    cairo_set_line_width(cr, stroke);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_source_rgba(cr, track.red, track.green, track.blue, track.alpha);
    cairo_arc(cr, cx, cy, radius, 0.0, kFullCircle);
    cairo_stroke(cr);

    // Subtle threshold marker tick at 35% (where speed == threshold)
    const double tick_r0 = radius - stroke * 0.52;
    const double tick_r1 = radius + stroke * 0.52;
    cairo_set_line_width(cr, 1.5);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, hc ? 0.55 : 0.25);
    cairo_move_to(cr, cx + std::cos(kThresholdAngle) * tick_r0,
                  cy + std::sin(kThresholdAngle) * tick_r0);
    cairo_line_to(cr, cx + std::cos(kThresholdAngle) * tick_r1,
                  cy + std::sin(kThresholdAngle) * tick_r1);
    cairo_stroke(cr);

    // Active activity arc
    const double clamped = std::clamp(level, 0.0, 1.0);
    if (clamped > 0.005) {
      cairo_set_line_width(cr, stroke);
      cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
      cairo_set_source_rgba(cr, color.red, color.green, color.blue,
                            color.alpha);
      cairo_arc(cr, cx, cy, radius, kStartAngle,
                kStartAngle + clamped * kFullCircle);
      cairo_stroke(cr);
    }
  };

  // Uniform stroke thickness for both single-ring and dual-ring layouts.
  const double stroke = 14.0;
  const double outer_r = (min_dim / 2.0) - (stroke / 2.0) - 3.0;
  if (self->watch_disk_) {
    const double inner_r = outer_r - stroke - 6.0;
    draw_ring(outer_r, stroke, self->display_net_,
              self->compute_color(self->net_above_));
    draw_ring(inner_r, stroke, self->display_disk_,
              self->compute_color(self->disk_above_));
  } else {
    draw_ring(outer_r, stroke, self->display_net_,
              self->compute_color(self->net_above_));
  }
}

void ActivityRing::on_style_changed(GObject* /*obj*/,
                                    GParamSpec* /*pspec*/,
                                    gpointer user_data) {
  auto* self = static_cast<ActivityRing*>(user_data);
  self->queue_draw();
}

}  // namespace lull
