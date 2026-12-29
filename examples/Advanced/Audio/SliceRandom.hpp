#pragma once
/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "Rhythm.hpp"

#include <random>

namespace ao::rhythm
{
struct StereoSpread : halp::knob_f32<"Stereo Spread", halp::range{0., 1., 0.}>
{
  halp_meta(
      description,
      "Chance of independent random choices on each slice. Zero links matching "
      "channels. One gives each channel its own sequence. Mono is unchanged.")
};

// Draw a fixed set of tickets per step, even when a branch skips some of them.
// This lets the channels link again after a different number of effects fired.
struct SliceRandom
{
  std::minstd_rand linked, local, selector;
  int channel{};

  void seed(unsigned value) noexcept
  {
    linked.seed(value);
    local.seed(value + 2654435761u * unsigned(channel));
    selector.seed(value + 2246822519u * unsigned(channel));
  }

  double common() noexcept
  {
    return (linked() - linked.min()) / double(linked.max() - linked.min() + 1);
  }

  template <int N>
  auto step(double spread) noexcept
  {
    const bool independent = channel > 0
        && (selector() - selector.min())
               < bounded(spread, 0., 1.) * (selector.max() - selector.min() + 1.);
    std::array<double, N> values;
    for(auto& v : values)
    {
      v = common();
      if(channel > 0)
      {
        const double own = (local() - local.min()) / double(local.max() - local.min() + 1);
        if(independent)
          v = own;
      }
    }
    return values;
  }
};
}
