#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <cmath>
#include <halp/safe_math.hpp>
#include <ossia/detail/math.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <random>
#include <span>

namespace ao::voice
{
inline constexpr int capacity = 256;
using Bank = std::array<float, capacity>;

enum class Mode
{
  Above,
  Below,
  Centered,
  FullRange,
  Alternating,
  Uniform,
  Edges,
  Center,
  Increment,
  CenteredStep,
  AlternatingStep,
  Harmonic,
  Subharmonic,
  OctavesUp,
  OctavesDown,
  Prime,
  Fibonacci,
  Geometric,
  Random,
  Balanced,
  Manual,
  Curve
};
enum class Scale
{
  Relative,
  Absolute,
  Multiply
};
enum class Bounds
{
  Free,
  Clamp,
  Wrap,
  Fold
};
enum class Order
{
  Forward,
  Reverse,
  CenterOut,
  OutsideIn,
  Shuffle,
  Rotate
};

struct Settings
{
  Mode mode{};
  Scale scale{};
  Bounds bounds{};
  Order order{};
  int count{2}, rotation{}, seed{1};
  float amount{1}, shape{}, lo{}, hi{1}, snap{}, step{1}, ratio{2};
  bool operator==(const Settings&) const = default;
};

inline double finite(double x, double fallback = 0.) noexcept
{
  return halp::safe_isfinite(x) ? x : fallback;
}

// One full permutation, with no rejection loop on the processing thread.
inline void shuffle(std::span<int> slots, std::minstd_rand& rng) noexcept
{
  for(int n = int(slots.size()); n > 1; --n)
    std::swap(slots[n - 1], slots[(rng() - rng.min()) % n]);
}

inline constexpr auto primes = [] {
  std::array<int, capacity> result{1};
  int n = 1;
  for(int p = 2; n < capacity; ++p)
  {
    bool prime = true;
    for(int d = 2; d * d <= p; ++d)
      if(p % d == 0)
      {
        prime = false;
        break;
      }
    if(prime)
      result[n++] = p;
  }
  return result;
}();

// Bake the per-index coordinates only when a control changes. Moving the
// reference value does not resample a curve or reroll a random stack.
struct Distribution
{
  std::array<double, capacity> offsets{};
  std::array<int, capacity> order{};
  double lo{}, hi{}, snap{};
  int count{};
  Bounds bounds{};
  enum Mapping
  {
    relative,
    absolute,
    ratio,
    asymmetric
  } mapping{};

  void
  configure(const Settings& s, const Bank& manual, auto&& curve, unsigned roll) noexcept
  {
    using enum Mode;
    count = std::clamp(s.count, 1, capacity);
    lo = finite(s.lo);
    hi = finite(s.hi, 1.);
    if(lo > hi)
      std::swap(lo, hi);
    snap = std::max(0., finite(s.snap));
    bounds = s.bounds;
    const double amount = std::max(0., finite(s.amount));
    const double depth = std::min(amount, 1.);
    const double r = std::clamp(finite(s.ratio, 2.), .001, 16.);
    const double step = finite(s.step);
    const double shape = std::exp2(3. * std::clamp(finite(s.shape), -1., 1.));
    mapping = s.scale == Scale::Multiply   ? ratio
              : s.scale == Scale::Absolute ? absolute
              : s.mode == Above || s.mode == Below || s.mode == FullRange
                      || s.mode == Center || s.mode == Edges || s.mode == Manual
                      || s.mode == Curve
                  ? asymmetric
                  : relative;
    std::minstd_rand rng{1u + unsigned(s.seed) + roll * 2654435761u};
    double f0 = 1., f1 = 2., sum = 0.;
    for(int i = 0; i < count; ++i)
    {
      const double u = double(i) / std::max(1, count - 1);
      const int alternating = (i % 2 ? 1 : -1) * ((i + 1) / 2);
      double v = 0.;
      switch(s.mode)
      {
        case Uniform:
          break;
        case Above:
          v = u;
          break;
        case Below:
          v = -u;
          break;
        case FullRange:
        case Centered:
          v = 2. * u - 1.;
          break;
        case Alternating:
          v = double(alternating) / std::max(1, count / 2);
          break;
        case Center:
          v = 1. - std::abs(2. * u - 1.);
          break;
        case Edges:
          v = std::abs(2. * u - 1.);
          break;
        case Increment:
        case CenteredStep:
        case AlternatingStep:
          mapping = absolute;
          v = step
              * (s.mode == Increment      ? double(i)
                 : s.mode == CenteredStep ? i - .5 * (count - 1)
                                          : alternating);
          break;
        case Harmonic:
        case Subharmonic:
        case OctavesUp:
        case OctavesDown:
        case Prime:
        case Fibonacci:
        case Geometric:
          mapping = ratio;
          switch(s.mode)
          {
            case Harmonic:
              v = i + 1.;
              break;
            case Subharmonic:
              v = 1. / (i + 1.);
              break;
            case Prime:
              v = 1. / primes[i];
              break;
            case Fibonacci:
              v = 1. / f0;
              f1 += f0;
              f0 = f1 - f0;
              break;
            case OctavesUp:
              v = std::ldexp(1., i);
              break;
            case OctavesDown:
              v = std::ldexp(1., -i);
              break;
            default:
              v = std::exp2(std::clamp(i * std::log2(r), -256., 256.));
              break;
          }
          v = depth == 1. ? v : std::lerp(1., v, depth);
          break;
        case Random:
        case Balanced:
          v = 2. * (rng() - rng.min()) / (rng.max() - rng.min()) - 1.;
          break;
        case Manual:
          v = 2. * finite(manual[i], .5) - 1.;
          break;
        case Curve:
          v = 2. * finite(curve(float(u)), .5) - 1.;
          break;
      }
      if(s.mode < Increment || s.mode >= Random)
      {
        v = std::clamp(v, -1., 1.);
        if(shape != 1.)
          v = std::copysign(std::pow(std::abs(v), shape), v);
        v *= mapping == absolute ? amount : depth;
        sum += v;
      }
      else if(mapping == absolute)
        v *= depth;
      offsets[i] = v;
      switch(s.order)
      {
        case Order::Reverse:
          order[i] = count - 1 - i;
          break;
        case Order::CenterOut:
          order[i] = (count - 1) / 2 + alternating;
          break;
        case Order::OutsideIn:
          order[i] = i % 2 ? count - 1 - i / 2 : i / 2;
          break;
        case Order::Rotate:
          order[i] = (i + count - s.rotation % count) % count;
          break;
        default:
          order[i] = i;
          break;
      }
    }
    if(s.mode == Balanced)
    {
      const double mean = sum / count;
      const double limit = mapping == absolute ? amount : depth;
      double peak = limit;
      for(int i = 0; i < count; ++i)
        peak = std::max(peak, std::abs(offsets[i] -= mean));
      if(peak > limit)
        for(int i = 0; i < count; ++i)
          offsets[i] *= limit / peak;
    }
    if(s.scale == Scale::Multiply && (s.mode < Increment || s.mode >= Random))
      for(int i = 0; i < count; ++i)
        offsets[i] = std::pow(r, offsets[i]);
    if(count == 1)
      offsets[0] = mapping == ratio ? 1. : 0.;
    if(s.order == Order::Shuffle)
      shuffle({order.data(), std::size_t(count)}, rng);
  }

  float at(double x, int index) const noexcept
  {
    const double d = offsets[order[index]];
    double y = x;
    switch(mapping)
    {
      case absolute:
        y += d;
        break;
      case ratio:
        y *= d;
        break;
      case relative:
        y += d * std::max(0., std::min(x - lo, hi - x));
        break;
      case asymmetric:
        y += d * (d < 0 ? x - lo : hi - x);
        break;
    }
    if(snap > 0.)
      y = snap * std::round(y / snap);
    if(bounds != Bounds::Free && lo == hi)
      y = lo;
    else if(bounds == Bounds::Clamp)
      y = std::clamp(y, lo, hi);
    else if(bounds == Bounds::Wrap)
      y = ossia::wrap(y, lo, hi);
    else if(bounds == Bounds::Fold)
      y = ossia::fold(y, lo, hi);
    constexpr double limit = std::numeric_limits<float>::max();
    return float(std::clamp(finite(y), -limit, limit));
  }
};
}
