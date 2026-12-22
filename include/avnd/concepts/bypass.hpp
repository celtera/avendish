#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

#include <avnd/common/concepts_polyfill.hpp>

#include <tuple>
#include <utility>

namespace avnd
{
/**
 * "bypass routes" concept: the ports between which the input goes unchanged when
 * the host bypasses the processor. A route has a pointer to a member of the inputs,
 * then one to each of the members of the outputs where it goes:
 *
 *   static constexpr auto bypass_routes()
 *   {
 *     return std::tuple{&ins::audio, &outs::audio, &outs::copy};
 *   }
 *
 * or there are several of them, each a tuple or a pair:
 *
 *     return std::tuple{
 *         std::pair{&ins::audio, &outs::audio}, std::pair{&ins::midi, &outs::midi}};
 *
 * An output gets a single input. A processor that does not say leaves the choice
 * to the host.
 */
template <typename T>
concept has_bypass_routes = requires {
  std::tuple_size<decltype(T::bypass_routes())>::value;
};

//! The processor has nothing to pass: bypassed, it is silent.
template <typename T>
concept tag_no_bypass = requires { T::no_bypass; };
}
