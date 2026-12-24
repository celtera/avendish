#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <boost/container/flat_map.hpp>
#include <boost/container/small_vector.hpp>
#include <halp/controls.hpp>
#include <halp/modules.hpp>

#include <map>
#include <span>

HALP_MODULE_EXPORT
namespace halp
{

template <typename T>
struct sample_accurate_values
{
  boost::container::small_flat_map<int, T, 16> values;
};

template <typename T>
struct accurate
    : T
    , sample_accurate_values<std::decay_t<decltype(T::value)>>
{
};

template <typename T>
struct timed_value
{
  T value;
  int frame;
};

/**
 * Every value received during the tick, in arrival order, each with the frame
 * it lands on relative to the start of the buffer.
 *
 * Unlike accurate<>, which keeps one value per frame, values sharing a frame
 * are all kept: use it when the number of messages matters, not only the
 * latest one.
 *
 * The room for them is fixed before processing starts, to at least two values
 * per frame and 1024. When more arrive in one tick, the first ones and the very
 * last one are kept, and `dropped` counts the others.
 */
template <typename T>
struct accurate_span : T
{
  std::span<timed_value<std::decay_t<decltype(T::value)>>> values;

  //! Messages of this tick that are missing from `values`. Optional: a port
  //! without this member works the same way. Set by the ossia binding.
  int dropped{};
};

}
