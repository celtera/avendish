#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

// Structured-binding aggregate backend (clang >= 21 / gcc >= 16), shared by the
// P1061 and reflection configs. Provides the flattened avnd::pfr::* interface,
// inlining recursive_group members and raw port arrays into the leaf list.
// Built on structured-binding packs, not std::meta (consteval-only, O(N^2)).

#include <avnd/common/aggregates.base.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

namespace avnd::pfr
{
template <typename T>
concept aggregate_argument = std::is_aggregate_v<std::decay_t<T>>;

namespace detail
{
template <class T, class U>
constexpr auto&& forward_like(U&& x) noexcept
{
  constexpr bool is_adding_const = std::is_const_v<std::remove_reference_t<T>>;
  if constexpr(std::is_lvalue_reference_v<T&&>)
  {
    if constexpr(is_adding_const)
      return std::as_const(x);
    else
      return static_cast<U&>(x);
  }
  else
  {
    if constexpr(is_adding_const)
      return std::move(std::as_const(x));
    else
      return std::move(x);
  }
}

// A struct opts into flattening by declaring `recursive_group` (cf. halp_flag).
template <typename T>
concept is_recursive_group = requires { std::remove_cvref_t<T>::recursive_group; };

// A raw array of class-typed ports expands into its elements.
template <typename S>
concept is_expandable_array
    = std::is_array_v<S> && std::is_class_v<std::remove_extent_t<S>>;

// A plain leaf port: neither a recursive group nor an expandable array.
template <typename T>
concept is_leaf = !is_recursive_group<std::remove_cvref_t<T>>
                  && !is_expandable_array<std::remove_cvref_t<T>>;

template <std::size_t... Counts>
struct cat_index
{
  static constexpr std::size_t N = (Counts + ... + 0);
  static constexpr auto value = [] {
    std::array<std::size_t, N> o{}, i{};
    constexpr std::size_t c[] = {Counts..., 0};
    std::size_t k = 0;
    for(std::size_t t = 0; t < sizeof...(Counts); t++)
      for(std::size_t j = 0; j < c[t]; j++)
      {
        o[k] = t;
        i[k] = j;
        k++;
      }
    return std::pair{o, i};
  }();
};

template <typename... Tups>
constexpr auto flat_cat(Tups... ts)
{
  using std::get;
  using I = cat_index<std::tuple_size_v<Tups>...>;
  using all_t = std::tuple<Tups...>;
  all_t all{ts...};
  return [&]<std::size_t... K>(std::index_sequence<K...>) {
    return tpl::tuple<std::tuple_element_t<
        I::value.second[K], std::tuple_element_t<I::value.first[K], all_t>>...>(
        get<I::value.second[K]>(get<I::value.first[K]>(all))...);
  }(std::make_index_sequence<I::N>{});
}

template <typename T>
constexpr auto flat_tie(T& v);

// Flatten one member reference: recurse into groups, expand arrays, else tie it.
template <typename E>
constexpr auto tie_one(E& e)
{
  using S = std::remove_cvref_t<E>;
  if constexpr(is_expandable_array<S>)
    return [&]<std::size_t... J>(std::index_sequence<J...>) {
      return flat_cat(tie_one(e[J])...);
    }(std::make_index_sequence<std::extent_v<S>>{});
  else if constexpr(is_recursive_group<S>)
    return flat_tie(e);
  else
    return tpl::tie(e);
}

// The flattened tuple of leaf references, via a structured-binding pack.
template <typename T>
constexpr auto flat_tie(T& v)
{
  auto&& [... elts] = v;
  if constexpr((is_leaf<decltype(elts)> && ...))
    // All-leaf level: tie in one pack expansion (avoids wide O(N^2) tuple_cat).
    return tpl::tie(elts...);
  else
    return flat_cat(tie_one(elts)...);
}

// The flattened tuple of leaf references.
template <typename T>
AVND_INLINE constexpr auto tie_as_tuple(T& val)
{
  return flat_tie(val);
}

template <typename Tup>
struct flat_typelist;
template <typename... Ts>
struct flat_typelist<tpl::tuple<Ts...>>
{
  using type = avnd::typelist<std::remove_cvref_t<Ts>...>;
};
}

// --- public interface ---
template <typename T>
using flat_tuple_t
    = decltype(detail::flat_tie(std::declval<std::remove_cvref_t<T>&>()));

// SFINAE-friendly: primary template is void* so tuple_size_v<non-aggregate>
// is a clean substitution failure in constraints; only aggregates get the size.
template <typename T>
inline constexpr void* tuple_size_v{};

template <typename T>
  requires(aggregate_argument<std::remove_cvref_t<T>>)
inline constexpr std::size_t tuple_size_v<T> = std::tuple_size_v<flat_tuple_t<T>>;

// Constrained to aggregates so that get<N>(some_std_tuple) falls back to the
// tuple's own get (matching the boost.pfr backend) instead of re-flattening it.
template <std::size_t N, typename T>
  requires(aggregate_argument<std::remove_cvref_t<T>>)
AVND_INLINE constexpr auto& get(T&& v)
{
  return tpl::get<N>(detail::flat_tie(v));
}

template <std::size_t N, typename T>
using tuple_element_t
    = std::remove_cvref_t<decltype(get<N>(std::declval<std::remove_cvref_t<T>&>()))>;

// Direct (non-flattened) decomposition, used on value types.
AVND_INLINE constexpr auto structure_to_typelist(const auto& s) noexcept
{
  const auto& [... elts] = s;
  return typelist<std::decay_t<decltype(elts)>...>{};
}
AVND_INLINE constexpr auto structure_to_tuple(const auto& s) noexcept
{
  const auto& [... elts] = s;
  return tpl::make_tuple(elts...);
}

template <typename S, typename F>
AVND_INLINE constexpr auto for_each_field(S&& s, F&& f) noexcept
{
  auto&& [... elts] = static_cast<S&&>(s);
  ((static_cast<F&&>(f)(detail::forward_like<S>(elts))), ...);
}
}

namespace avnd
{
// Flattened leaf typelist.
template <typename T>
using as_typelist = typename pfr::detail::flat_typelist<decltype(pfr::detail::flat_tie(
    std::declval<std::remove_cvref_t<T>&>()))>::type;

// Member-index machinery (raw struct order).
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wundefined-internal"
#pragma clang diagnostic ignored "-Wundefined-var-template"
#endif

template <class T>
struct fake_object_wrapper
{
  T const value;
};

template <class T>
extern const fake_object_wrapper<T> fake_object_for_indices;

template <class T>
static constexpr auto fake_object_member_ptrs = []() {
  auto&& [... ref] = fake_object_for_indices<T>.value;
  return std::array{static_cast<void const*>(std::addressof(ref))...};
}();

template <auto MemPtr>
static constexpr size_t index_of = []<class T, class V>(V T::* p) {
  return std::find(
             fake_object_member_ptrs<T>.begin(), fake_object_member_ptrs<T>.end(),
             std::addressof(fake_object_for_indices<T>.value.*p))
         - fake_object_member_ptrs<T>.begin();
}(MemPtr);

#ifdef __clang__
#pragma clang diagnostic pop
#endif
template <auto M>
static constexpr int index_in_struct_static()
{
  static constexpr auto idx = index_of<M>;
  return idx;
}
}
