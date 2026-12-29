#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <halp/polyfill.hpp>
#include <halp/static_string.hpp>

#include <array>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace halp
{
// Combobox whose items are set at runtime via update_items. Bindings without
// support leave update_items empty and use the static range() fallback.
template <static_string lit>
struct dynamic_combobox
{
  enum widget
  {
    combobox
  };

  struct range
  {
    std::array<std::string_view, 1> values{"-"};
    int init{0};
  };

  static clang_buggy_consteval auto name() { return std::string_view{lit.value}; }

  int value{0};

  std::function<void(std::vector<std::string>)> update_items;

  operator int&() noexcept { return value; }
  operator const int&() const noexcept { return value; }
  auto& operator=(int t) noexcept
  {
    value = t;
    return *this;
  }
};

// Like dynamic_combobox, but the selected name survives a reordered list.
// The static fallback also uses the name as its value, not position zero.
template <static_string lit, static_string init_value = "">
struct dynamic_string_combobox
{
  enum widget
  {
    combobox
  };

  struct range
  {
    std::array<std::pair<const char*, const char*>, 1> values{
        {{init_value.value, init_value.value}}};
    const char* init{init_value.value};
  };

  static clang_buggy_consteval auto name() { return std::string_view{lit.value}; }

  std::string value{init_value.value};
  std::function<void(std::vector<std::string>)> update_items;

  operator std::string&() noexcept { return value; }
  operator const std::string&() const noexcept { return value; }
  auto& operator=(std::string t) noexcept
  {
    value = std::move(t);
    return *this;
  }
};
}
