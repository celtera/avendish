#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <halp/modules.hpp>

#include <charconv>
#include <cstdint>
#include <cstring>
#include <system_error>
#include <type_traits>

// libc++ can declare floating-point overloads unavailable for the deployment
// target (notably macOS < 26). Keep the private, header-only implementation
// behind this adapter: the public Boost.Charconv API needs a binary library.
#if !defined(__cpp_lib_to_chars) || defined(_LIBCPP_VERSION)
#include <boost/charconv/detail/fast_float/fast_float.hpp>
#endif

HALP_MODULE_EXPORT
namespace halp
{
template <typename T>
[[nodiscard]] inline std::from_chars_result
from_chars(const char* first, const char* last, T& value) noexcept
{
#if !defined(__cpp_lib_to_chars) || defined(_LIBCPP_VERSION)
  if constexpr(std::is_same_v<T, float> || std::is_same_v<T, double>)
  {
    // fast_float writes zero or infinity on range errors. std::from_chars
    // leaves the destination untouched on failure.
    T tmp{};
    const auto r = boost::charconv::detail::fast_float::from_chars(first, last, tmp);
    if(r.ec != std::errc{})
      return {r.ptr, r.ec};

#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__
    // Clang can elide fast_float's NaN and infinity stores under -ffast-math.
    // After a successful parse the spelling and end pointer are already known.
    const bool negative = *first == '-';
    const char c = first[negative];
    if(c == 'n' || c == 'N' || c == 'i' || c == 'I')
    {
      using U = std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;
      constexpr U inf_bits = sizeof(T) == 4 ? 0x7f800000u : 0x7ff0000000000000ull;
      constexpr U nan_bits = sizeof(T) == 4 ? 0x7fc00000u : 0x7ff8000000000000ull;
      const U sign = U(negative) << (sizeof(T) * 8 - 1);
      const U bits = sign | ((c == 'n' || c == 'N') ? nan_bits : inf_bits);
      std::memcpy(&value, &bits, sizeof(T));
    }
    else
#endif
      value = tmp;
    return {r.ptr, r.ec};
  }
  else
#elif defined(_MSVC_STL_VERSION)
  // Microsoft's STL writes infinity or zero even on result_out_of_range.
  // Commit the parsed value only on success, as for fast_float above.
  if constexpr(std::is_floating_point_v<T>)
  {
    T tmp{};
    const auto r = std::from_chars(first, last, tmp);
    if(r.ec == std::errc{})
      value = tmp;
    return r;
  }
  else
#endif
    return std::from_chars(first, last, value);
}
}
