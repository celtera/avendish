#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <halp/from_chars.hpp>
#include <halp/safe_math.hpp>

#include <cmath>
#include <limits>
#include <string_view>
#include <type_traits>

namespace avnd
{
// Hosts accept numeric prefixes (e.g. "120bpm"), including fractional values
// for integer controls. Do not cast NaN or an out-of-range double to an integer.
template <typename T>
bool parse_number_prefix(std::string_view text, T& out) noexcept
{
  if(text.empty())
    return false;
  double value{};
  const auto r = halp::from_chars(text.data(), text.data() + text.size(), value);
  if(r.ec != std::errc{})
    return false;
  if constexpr(std::is_integral_v<T> && !std::is_same_v<T, bool>)
  {
    if(!halp::safe_isfinite(value))
      return false;
    value = std::trunc(value);
    // The exclusive upper bound is exact even for 64-bit integers.
    if(value < std::numeric_limits<T>::lowest()
       || value >= std::ldexp(1., std::numeric_limits<T>::digits))
      return false;
  }
  out = static_cast<T>(value);
  return true;
}
}
