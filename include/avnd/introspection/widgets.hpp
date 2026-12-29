#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <avnd/introspection/mapper.hpp>
#include <avnd/introspection/range.hpp>
#include <avnd/introspection/smooth.hpp>

#include <avnd/common/enum_reflection.hpp>

#include <array>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace avnd
{

// Utilities for mapping enums

template <std::size_t N>
static constexpr std::array<std::string_view, N>
to_string_view_array(const char* const (&a)[N])
{
  return [&]<std::size_t... I>(
             std::index_sequence<I...>) -> std::array<std::string_view, N> {
    return {{a[I]...}};
  }(std::make_index_sequence<N>{});
}

template <std::size_t N>
static constexpr std::array<std::string_view, N>
to_string_view_array(const std::string_view (&a)[N])
{
  return [&]<std::size_t... I>(
             std::index_sequence<I...>) -> std::array<std::string_view, N> {
    return {{a[I]...}};
  }(std::make_index_sequence<N>{});
}

template <std::size_t N>
static constexpr std::array<std::string_view, N>
to_string_view_array(const std::array<const char*, N>& a)
{
  return [&]<std::size_t... I>(
             std::index_sequence<I...>) -> std::array<std::string_view, N> {
    return {{a[I]...}};
  }(std::make_index_sequence<N>{});
}

template <typename T, std::size_t N>
static constexpr std::array<std::string_view, N>
to_string_view_array(const std::pair<std::string_view, T> (&a)[N])
{
  return [&]<std::size_t... I>(
             std::index_sequence<I...>) -> std::array<std::string_view, N> {
    return {{a[I].first...}};
  }(std::make_index_sequence<N>{});
}

// For combo_pair<T> and similar types with a .first string_view member
template <typename T, std::size_t N>
  requires(!std::is_convertible_v<T, std::string_view> && requires(T t) {
    { t.first } -> std::convertible_to<std::string_view>;
  })
static constexpr std::array<std::string_view, N>
to_string_view_array(const T (&a)[N])
{
  return [&]<std::size_t... I>(
             std::index_sequence<I...>) -> std::array<std::string_view, N> {
    return {{a[I].first...}};
  }(std::make_index_sequence<N>{});
}

template <typename T, std::size_t N>
  requires requires(T t) { std::string_view{t.first}; }
static constexpr auto to_string_view_array(const std::array<T, N>& a)
{
  std::array<std::string_view, N> names;
  for(std::size_t i = 0; i < N; ++i)
    names[i] = a[i].first;
  return names;
}

template <std::size_t N>
static constexpr std::array<std::string_view, N>
to_string_view_array(const std::array<std::string_view, N>& a)
{
  return a;
}

template <typename T>
consteval int get_enum_choices_count()
{
  if constexpr(requires { std::size(get_range<T>().values()); })
  {
    return std::ssize(get_range<T>().values());
  }
  else if constexpr(requires { std::size(get_range<T>().values); })
  {
    return std::ssize(get_range<T>().values);
  }
  else
  {
    return avnd::enum_count<std::decay_t<decltype(T::value)>>();
  }
}

template <typename T>
consteval auto get_enum_choices()
{
  if constexpr(requires { std::size(get_range<T>().values()); })
  {
    return to_string_view_array(get_range<T>().values());
  }
  else if constexpr(requires { std::size(get_range<T>().values); })
  {
    return to_string_view_array(get_range<T>().values);
  }
  else
  {
    return std::array<std::string_view, 0>{};
  }
}

template <typename T, std::size_t N>
constexpr auto to_const_char_array(const T (&val)[N])
{
  //using pair_type = typename std::decay_t<decltype(val)>::value_type;
  using value_type = std::decay_t<decltype(T::second)>;

  std::array<std::pair<const char*, value_type>, N> choices_cstr;
  for(int i = 0; i < N; i++)
  {
    choices_cstr[i].first = val[i].first.data();
    choices_cstr[i].second = val[i].second;
  }
  return choices_cstr;
}

template <std::size_t N, typename T>
constexpr auto to_const_char_array(const std::array<std::pair<const char*, T>, N>& val)
{
  return val;
}

template <std::size_t N, typename T>
constexpr auto
to_const_char_array(const std::array<std::pair<std::string_view, T>, N>& val)
{
  std::array<const char*, N> choices_cstr;
  for(int i = 0; i < N; i++)
    choices_cstr[i] = val[i].data();
  return choices_cstr;
}

template <std::size_t N>
constexpr auto to_const_char_array(const std::string_view (&val)[N])
{
  std::array<const char*, N> choices_cstr;
  for(int i = 0; i < N; i++)
    choices_cstr[i] = val[i].data();
  return choices_cstr;
}

template <std::size_t N>
constexpr auto to_const_char_array(const std::array<std::string_view, N>& val)
{
  std::array<const char*, N> choices_cstr;
  for(int i = 0; i < N; i++)
    choices_cstr[i] = val[i].data();
  return choices_cstr;
}

std::vector<std::string> to_enum_range(const auto& in)
{
  std::vector<std::string> vec;
  vec.reserve(std::size(in));
  for(const auto& entry : in)
  {
    if constexpr(requires { entry.first; })
      vec.emplace_back(entry.first);
    else
      vec.emplace_back(entry);
  }
  return vec;
}

}
