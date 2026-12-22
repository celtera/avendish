#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

#include <avnd/common/concepts_polyfill.hpp>

namespace avnd
{
/**
 * "bypass" concept: the ports between which the input goes unchanged when the
 * host bypasses the processor. They are given by their position in the inputs
 * and the outputs, controls included, e.g.
 *
 *   struct bypass { enum { input = 1, output = 0 }; };
 *
 * or anything else with such constants. A processor that does not say leaves
 * the choice to the host.
 */
template <typename T>
concept has_bypass_ports = requires {
  { int(T::bypass::input) };
  { int(T::bypass::output) };
};

//! The processor has nothing to pass: bypassed, it is silent.
template <typename T>
concept tag_no_bypass = requires { T::no_bypass; };
}
