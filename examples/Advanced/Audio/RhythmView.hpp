#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <cmath>
#include <halp/custom_widgets.hpp>
#include <halp/layout.hpp>
#include <halp/safe_math.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <functional>
#include <random>
#include <string>

namespace ao::rhythm
{
// Only the selected window crosses the UI boundary. Decimation has a fixed
// work limit regardless of loop duration or channel count.
struct Preview
{
  std::array<float, 128> waveform{}, minimum{};
  float phase{};
  float cursor{};
  int index{};
  bool active{}, bypassed{}, held{}, pending{};
  int available{};
  enum State
  {
    None,
    Waiting,
    Recording,
    Repeating,
    Finished,
    Ready,
    Scrubbing,
    Live,
    NoCarrier,
    SilentCarrier
  } state{};

  const char* status() const noexcept
  {
    if(bypassed)
      return held ? "Bypassed - source held" : "Bypassed";
    if(pending)
      return held ? "Trigger queued - source held" : "Trigger queued";
    if(state == Waiting)
      return held ? "Pad unavailable - release Freeze" : "Waiting for history";
    if(state == Finished)
      return held ? "Finished - source held" : "Finished";
    if(held)
      return "Source held";
    switch(state)
    {
      case Recording:
        return "Recording...";
      case Repeating:
        return "Repeating";
      case Ready:
        return "Ready";
      case Scrubbing:
        return "Scratching";
      case Live:
        return "Live";
      case NoCarrier:
        return "No carrier connected";
      case SilentCarrier:
        return "Carrier silent - check Carrier input";
      default:
        return nullptr;
    }
  }
};

struct PreviewItem
{
  static constexpr double width() { return 320.; }
  Preview preview;
  std::function<void()> update;
  void show(Preview p)
  {
    preview = p;
    if(update)
      update();
  }
  static void rect(auto& ctx, halp::colors color, double x, double y, double w, double h)
  {
    ctx.set_fill_color(ctx.to_rgba(color));
    ctx.begin_path();
    ctx.draw_rect(x, y, w, h);
    ctx.fill();
  }
  static void text(auto& ctx, double x, double y, const char* label)
  {
    ctx.set_fill_color(ctx.to_rgba(halp::colors::light));
    ctx.begin_path();
    ctx.draw_text(x, y, label);
    ctx.fill();
  }
};

struct Display : PreviewItem
{
  static constexpr double pad = 2., left = 7., top = 24., bottom = top + 120.;
  static constexpr double height() { return bottom + pad; }
  double panel_width{PreviewItem::width()};
  double width() const noexcept { return panel_width; }
  void set_width(double w) noexcept { panel_width = std::max(w, PreviewItem::width()); }
  double span() const noexcept { return width() - 2. * left; }
  double x_of(double pos) const noexcept { return left + span() * std::clamp(pos, 0., 1.); }
  double position(double x) const noexcept { return std::clamp((x - left) / span(), 0., 1.); }

  static void marker(auto& ctx, double x, halp::colors color, bool handle)
  {
    ctx.begin_path();
    ctx.draw_line(x, top, x, bottom);
    ctx.set_stroke_color(color);
    ctx.set_stroke_width(1.);
    ctx.stroke();
    if(handle)
    {
      ctx.begin_path();
      ctx.move_to(x - 4., top - 8.);
      ctx.line_to(x + 4., top - 8.);
      ctx.line_to(x, top - 1.);
      ctx.set_fill_color(color);
      ctx.fill();
    }
  }

  void paint(auto ctx)
  {
    using enum halp::colors;
    ctx.begin_path();
    ctx.draw_rounded_rect(pad, pad, width() - 2. * pad, height() - 2. * pad, 3.);
    ctx.set_fill_color(background_darker);
    ctx.fill();
    if(const char* label = preview.status())
    {
      ctx.set_font_size(9.);
      ctx.begin_path();
      ctx.draw_text(left, pad + 11., label);
      ctx.set_fill_color(lighter);
      ctx.fill();
    }

    // The preview contains just the playing slice, even in a multi-pad bank.
    // Draw its two envelopes as a single silhouette, not separate meter bars.
    constexpr double mid_y = (top + bottom) / 2., scale = (bottom - top) / 2.;
    const int n = int(preview.waveform.size());
    const double dx = span() / (n - 1);
    ctx.begin_path();
    ctx.move_to(left, mid_y);
    for(int i = 0; i < n; ++i)
      ctx.line_to(left + i * dx, mid_y - scale * preview.waveform[i]);
    for(int i = n - 1; i >= 0; --i)
      ctx.line_to(left + i * dx, mid_y - scale * preview.minimum[i]);
    ctx.set_fill_color(waveform);
    ctx.fill();
    marker_line(ctx, mid_y);
    if(preview.active && preview.state != Preview::Waiting)
      marker(ctx, x_of(preview.cursor), runtime_value_light, false);
  }

  void marker_line(auto& ctx, double y) const
  {
    ctx.begin_path();
    ctx.draw_line(left, y, left + span(), y);
    ctx.set_stroke_width(1.);
    ctx.set_stroke_color(halp::colors::waveform);
    ctx.stroke();
  }
};

struct Readout : PreviewItem
{
  static constexpr double height() { return 20.; }
  void paint(auto ctx)
  {
    if(const char* label = preview.status())
      text(ctx, 6., 14., label);
  }
};

struct MotorMeter : PreviewItem
{
  static constexpr double height() { return 24.; }
  void paint(auto ctx)
  {
    rect(ctx, halp::colors::background_darker, 0, 0, width(), height());
    rect(
        ctx, halp::colors::runtime_value_mid, 0, height() - 5, width() * preview.cursor,
        5);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "Speed: %.2fx", preview.cursor);
    text(ctx, 6, 14, preview.status() ? preview.status() : preview.active ? buf : "");
  }
};

struct Pads : PreviewItem
{
  static constexpr double height() { return 128.; }
  std::function<void(int)> hit;
  bool mouse_press(double x, double y)
  {
    if(hit)
      hit(1 + std::clamp(int(4 * x / width()), 0, 3)
          + 4 * std::clamp(int(4 * y / height()), 0, 3));
    return true;
  }
  bool mouse_release(double, double) { return true; }
  void paint(auto ctx)
  {
    using enum halp::colors;
    for(int i = 0; i < 16; ++i)
    {
      const double x = i % 4 * width() / 4, y = i / 4 * height() / 4;
      const bool selected = preview.active && preview.index == i + 1;
      rect(
          ctx,
          selected                ? runtime_value_mid
          : i < preview.available ? editable_value_dark
                                  : background_darker,
          x, y, width() / 4 - 2, height() / 4 - 2);
      char buf[12];
      std::snprintf(
          buf, sizeof(buf), "%02d%s", i + 1, i >= preview.available ? " -" : "");
      text(ctx, x + 29, y + 20, buf);
    }
  }
};

struct RatioEdit : PreviewItem
{
  static constexpr double height() { return 26.; }
  static constexpr std::array<float, 7> ratios{.125f,   .25f, 1.f / 3, .5f,
                                               2.f / 3, .75f, 1.f};
  float value{};
  halp::transaction<float> transaction;
  bool mouse_press(double x, double)
  {
    transaction.start();
    transaction.update(ratios[std::clamp(int(7 * x / width()), 0, 6)]);
    return true;
  }
  bool mouse_release(double, double)
  {
    transaction.commit();
    return true;
  }
  void paint(auto ctx)
  {
    using enum halp::colors;
    constexpr const char* labels[]{"1/8", "1/4", "1/3", "1/2", "2/3", "3/4", "1"};
    for(int i = 0; i < 7; ++i)
    {
      const double x = i * width() / 7;
      rect(
          ctx, std::abs(value - ratios[i]) < 1e-5 ? editable_value_mid : background_dark,
          x, 0, width() / 7 - 2, height());
      text(ctx, x + 10, 17, labels[i]);
    }
  }
};

struct ScrubEdit : Display
{
  std::function<void(bool)> grab;
  float value{};
  halp::transaction<float> transaction;
  bool mouse_press(double x, double y)
  {
    if(grab)
      grab(true);
    transaction.start();
    return mouse_move(x, y);
  }
  bool mouse_move(double x, double)
  {
    value = position(x);
    transaction.update(value);
    return true;
  }
  bool mouse_release(double, double)
  {
    if(grab)
      grab(false);
    transaction.commit();
    return true;
  }
  void paint(auto ctx)
  {
    Display::paint(ctx);
    marker(ctx, x_of(value), halp::colors::lighter, true);
  }
};

struct WindowEdit : Display
{
  std::array<double, 2> values{};
  halp::multi_transaction transaction;
  int handle{};
  void paint(auto ctx)
  {
    Display::paint(ctx);
    const auto [lo, hi] = std::minmax(values[0], values[1]);
    const double a = x_of(lo), b = x_of(hi);
    auto shade = ctx.to_rgba(halp::colors::background_darker);
    shade.a = 190;
    ctx.begin_path();
    ctx.draw_rect(left, top, a - left, bottom - top);
    ctx.draw_rect(b, top, left + span() - b, bottom - top);
    ctx.set_fill_color(shade);
    ctx.fill();
    marker(ctx, a, halp::colors::lighter, true);
    marker(ctx, b, halp::colors::lighter, true);
  }
  bool mouse_press(double x, double y)
  {
    handle = std::abs(position(x) - values[0]) > std::abs(position(x) - values[1]);
    transaction.start();
    return mouse_move(x, y);
  }
  bool mouse_move(double x, double)
  {
    transaction.update(handle, position(x));
    return true;
  }
  bool mouse_release(double, double)
  {
    transaction.commit();
    return true;
  }
};

enum class Steps
{
  Gain,
  Pitch,
  Weights,
  Order
};
template <int N, Steps Kind = Steps::Gain>
struct StepEdit : PreviewItem
{
  static constexpr double height() { return Kind == Steps::Order ? 198. : 94.; }
  static constexpr double area = height() - 22.;
  std::array<float, N> value{};
  halp::transaction<std::array<float, N>> transaction;
  std::function<void(std::string)> copy_text;
  std::function<std::string()> paste_text;
  int steps{N}, previous{-1};
  float length{1.f};
  bool enabled{true}, erasing{}, editing{};
  std::minstd_rand rng{std::random_device{}()};
  static float snap(float v)
  {
    if constexpr(Kind == Steps::Pitch)
      return std::round(v * 48) / 48;
    if constexpr(Kind == Steps::Order)
      return std::round(v * 15) / 15;
    return v;
  }
  static constexpr float neutral(int index)
  {
    if constexpr(Kind == Steps::Pitch)
      return .5f;
    if constexpr(Kind == Steps::Order)
      return index / 15.f;
    return 0.f;
  }
  void paint(auto ctx)
  {
    using enum halp::colors;
    rect(ctx, background_darker, 0, 0, width(), height());
    const double dx = width() / steps;
    for(int i = 0; i < steps; ++i)
    {
      double v = std::clamp(double(value[i]), 0., 1.);
      const auto color = !enabled                 ? background_mid
                         : preview.index == i + 1 ? runtime_value_mid
                                                  : editable_value_mid;
      if constexpr(Kind == Steps::Order)
      {
        constexpr double dy = area / 16.;
        for(int j = 0; j < 16; ++j)
          rect(
              ctx,
              j == std::round(15. * v)
                  ? color
                  : (j % 4 && i % 4 ? background_dark : background_mid),
              i * dx, j * dy, dx - 1, dy - 1);
        if(dx > 30.)
        {
          char buf[12];
          std::snprintf(buf, sizeof(buf), "%d", 1 + int(std::round(15. * v)));
          text(ctx, i * dx + 2, (std::round(15. * v) + 1) * dy - 1, buf);
        }
      }
      else
      {
        const double h = v * (area - 1.) + 1.;
        rect(ctx, i % 4 ? background_dark : background_mid, i * dx, 0, dx - 1, area);
        rect(ctx, color, i * dx, area - h, (dx - 1) * length, h);
        if constexpr(Kind != Steps::Gain)
        {
          char buf[16];
          if constexpr(Kind == Steps::Pitch)
            std::snprintf(buf, sizeof(buf), "%d", int(std::round(48 * (v - .5))));
          else
            std::snprintf(buf, sizeof(buf), "x%d", 1 << i);
          text(ctx, i * dx + 1, 14, buf);
        }
      }
    }
    if constexpr(Kind == Steps::Pitch)
      rect(ctx, light, 0, area / 2, width(), 1);
    constexpr std::array actions{"Clear", "Random", "Copy", "Paste"};
    for(int i = 0; i < 4; i++)
    {
      rect(
          ctx, enabled ? background_mid : background_dark, i * 80., area + 2., 79., 20.);
      text(ctx, i * 80. + 16., area + 16., actions[i]);
    }
  }
  float roll() { return snap(float(rng() - rng.min()) / (rng.max() - rng.min())); }
  void toolbar(int action)
  {
    if(action == 2)
    {
      if(!copy_text)
        return;
      std::string text;
      for(int i = 0; i < steps; ++i)
      {
        char buf[24];
        auto result = std::to_chars(buf, buf + sizeof(buf), value[i]);
        text.append(buf, result.ptr);
        text += ' ';
      }
      copy_text(std::move(text));
      return;
    }
    auto next = value;
    if(action == 3)
    {
      if(!paste_text)
        return;
      const auto text = paste_text();
      const auto* cursor = text.data();
      const auto* end = cursor + text.size();
      for(int i = 0; i < steps; ++i)
      {
        while(cursor != end && (*cursor == ' ' || *cursor == '\n' || *cursor == '\t'))
          ++cursor;
        if(cursor == end)
          break;
        float v{};
        auto parsed = std::from_chars(cursor, end, v);
        if(parsed.ec != std::errc{} || !halp::safe_isfinite(v) || v < 0 || v > 1)
          return;
        next[i] = snap(v);
        cursor = parsed.ptr;
      }
    }
    else
      for(int i = 0; i < steps; ++i)
        next[i] = action ? roll() : neutral(i);
    transaction.start();
    transaction.update(next);
    transaction.commit();
  }
  bool mouse_press(auto event)
  {
    if(!enabled)
      return false;
    if(event.y >= area)
    {
      toolbar(std::clamp(int(event.x / 80), 0, 3));
      return true;
    }
    if(event.modifiers & event.shift)
    {
      const int i = std::clamp(int(steps * event.x / width()), 0, steps - 1);
      auto next = value;
      next[i] = roll();
      transaction.start();
      transaction.update(next);
      transaction.commit();
      return true;
    }
    erasing = event.button == event.right;
    editing = true;
    transaction.start();
    previous = -1;
    return mouse_move(event.x, event.y);
  }
  bool mouse_move(double x, double y)
  {
    if(!editing)
      return false;
    const int next = std::clamp(int(steps * x / width()), 0, steps - 1);
    const float target = Kind == Steps::Order
                             ? std::clamp(int(y * 16. / area), 0, 15) / 15.f
                             : std::clamp(1. - y / area, 0., 1.);
    if(previous >= 0 && next != previous)
    {
      const int dir = next > previous ? 1 : -1;
      for(int j = previous + dir; j != next; j += dir)
        value[j] = erasing ? neutral(j)
                           : snap(
                                 std::lerp(
                                     value[previous], target,
                                     float(j - previous) / (next - previous)));
    }
    previous = next;
    value[next] = erasing ? neutral(next) : snap(target);
    transaction.update(value);
    return true;
  }
  bool mouse_release(double, double)
  {
    if(editing)
      transaction.commit();
    editing = false;
    return true;
  }
};

template <typename UI>
struct PreviewBus
{
  static void process_message(UI& ui, Preview p) { ui.display.show(p); }
};
}
