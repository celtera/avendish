#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "VoiceDistribution.hpp"

#include <halp/callback.hpp>
#include <halp/controls.hpp>
#include <halp/custom_widgets.hpp>
#include <halp/layout.hpp>
#include <halp/meta.hpp>
#include <halp/sample_accurate_controls.hpp>
#include <ossia/network/value/value.hpp>

#include <cstdio>

namespace ao::voice
{
using Count = halp::spinbox_i32<"Count", halp::range{1, capacity, 2}>;
using Seed = halp::spinbox_i32<"Seed", halp::range{0, 1000000, 1}>;
using List = std::vector<ossia::value>;

template <halp::static_string Name, int Initial>
struct Sliders
{
  static consteval auto name() { return std::string_view{Name.value}; }
  enum widget
  {
    multi_slider
  };
  struct range
  {
    float min = 0.f, max = 1.f, init = Initial / 2.f;
  };
  Bank value = [] {
    Bank b;
    b.fill(Initial / 2.f);
    return b;
  }();
};

struct Preview
{
  Bank values{};
  float reference{};
  int count{};
  // -1: no destination (including a rest), -2: broadcast.
  int destination{-1};
  static constexpr int all = -2;
};

template<int Height>
struct Graph
{
  std::function<void()> update;
  Preview preview{};
  double w{340.};
  bool editable{}, routing{};

  static constexpr double height() noexcept { return Height; }
  double width() const noexcept { return w; }
  void set_width(double v) noexcept { w = std::max(340., v); }
  void show(const Preview& p)
  {
    preview = p;
    if(update)
      update();
  }
  void paint(auto ctx)
  {
    using enum halp::colors;
    ctx.begin_path();
    ctx.draw_rounded_rect(1., 1., w - 2., height() - 2., 3.);
    ctx.set_fill_color(background_darker);
    ctx.fill();
    const int n = preview.count;
    if(!n)
      return;
    const double dx = (w - 12.) / n;
    const auto [low, high]
        = std::minmax_element(preview.values.begin(), preview.values.begin() + n);
    const double lo = editable ? 0. : std::min({0.f, preview.reference, *low});
    double hi = editable ? 1. : std::max({0.f, preview.reference, *high});
    if(hi == lo || (lo >= 0. && hi < 1.))
      hi = 1.;
    const auto y
        = [&](double v) { return 22. + (hi - v) / (hi - lo) * (height() - 30.); };
    const double base = y(preview.reference);
    for(int i = 0; i < n; ++i)
    {
      const double top = y(preview.values[i]);
      const double x = 6. + i * dx;
      ctx.begin_path();
      ctx.draw_rect(
          x, std::min(base, top), std::max(.9, dx - 2.),
          std::max(1., std::abs(base - top)));
      auto fill = ctx.to_rgba(editable ? editable_value_mid : runtime_value_mid);
      if(!editable)
        fill.a = 110;
      ctx.set_fill_color(fill);
      ctx.fill();
      if(!editable)
      {
        ctx.begin_path();
        ctx.draw_rect(x, std::round(top), std::max(.9, dx - 2.), 1.);
        ctx.set_fill_color(runtime_value_light);
        ctx.fill();
      }
      if(dx >= 45.)
      {
        char label[32];
        std::snprintf(
              label, sizeof label, "%.4g",
              editable && !routing ? 2. * preview.values[i] - 1.
                                   : double(preview.values[i]));
        ctx.set_font_size(9.);
        ctx.begin_path();
        ctx.draw_text(x, 2., dx - 2., 18., label);
        ctx.set_fill_color(lighter);
        ctx.fill();
      }
    }
    ctx.begin_path();
    ctx.draw_rect(5., std::round(base), w - 10., 1.);
    ctx.set_fill_color(mid);
    ctx.fill();
  }
};

// A destination is a discrete choice, not a measured level. Source order
// uses the same cells but labels each output with its original index.
struct Strip : Graph<28>
{
  void paint(auto ctx)
  {
    using enum halp::colors;
    const int n = preview.count;
    if(!n)
      return;
    ctx.set_font_size(10.);
    for(int i = 0; i < n; ++i)
    {
      const double x = std::round(6. + i * (w - 12.) / n);
      const double right = std::round(6. + (i + 1) * (w - 12.) / n);
      const double width = std::max(1., right - x - (n > 96 ? 0. : 1.));
      const bool current = routing && (preview.destination == i || preview.destination == Preview::all);
      const bool enabled = !routing || preview.values[i] > 0;
      ctx.begin_path();
      ctx.draw_rect(x, 2., width, height() - 4.);
      ctx.set_fill_color(current ? runtime_value_light : enabled ? background_lighter : background_darker);
      ctx.fill();
      if(width >= 18.)
      {
        char label[8];
        std::snprintf(label, sizeof label, "%d", routing ? i + 1 : int(preview.values[i]));
        ctx.begin_path();
        ctx.draw_text(x, 2., width, height() - 4., label);
        ctx.set_fill_color(current ? background_darker : enabled ? lighter : mid);
        ctx.fill();
      }
    }
  }
};

// Only the source bank is editable. Never apply output ordering or scaling here.
struct Bars : Graph<110>
{
  halp_flag(show_port_label);
  halp::transaction<Bank> transaction;
  Bank value{};
  int previous{-1};
  bool mouse_press(double x, double y)
  {
    if(!editable || !preview.count)
      return false;
    transaction.start();
    previous = -1;
    return mouse_move(x, y);
  }
  bool mouse_move(double x, double y)
  {
    if(!editable || !preview.count)
      return false;
    const int i
        = std::clamp(int((x - 6.) * preview.count / (w - 12.)), 0, preview.count - 1);
    const float v = std::clamp(1. - (y - 22.) / (height() - 30.), 0., 1.);
    if(previous >= 0 && previous != i)
      for(int j = std::min(previous, i) + 1; j < std::max(previous, i); ++j)
        value[j] = std::lerp(value[previous], v, float(j - previous) / (i - previous));
    previous = i;
    value[i] = v;
    transaction.update(value);
    return true;
  }
  bool mouse_release(double, double)
  {
    if(previous < 0)
      return false;
    previous = -1;
    transaction.commit();
    return true;
  }
};
}
