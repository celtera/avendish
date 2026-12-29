#pragma once
#include <avnd/binding/ossia/ossia_to_curve.hpp>
#include <avnd/binding/ossia/value.hpp>
#include <avnd/common/enum_reflection.hpp>
#include <avnd/concepts/dynamic_items.hpp>
#include <avnd/concepts/folder_items.hpp>
#include <avnd/concepts/field_names.hpp>
#include <avnd/concepts/generic.hpp>
#include <avnd/concepts/parameter.hpp>
#include <avnd/concepts/tensor.hpp>
#include <avnd/introspection/range.hpp>
#include <avnd/introspection/type_wrapper.hpp>
#include <avnd/introspection/vecf.hpp>
#include <boost/mp11/algorithm.hpp>
#include <ossia/detail/parse_strict.hpp>
#include <ossia/math/safe_math.hpp>
#include <ossia/network/value/value.hpp>
#include <ossia/network/value/value_conversion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <type_traits>
#include <vector>
namespace oscr
{
// For interleaving / deinterleaving fft:
// https://stackoverflow.com/a/55112294/1495627
static constexpr int source_index(int i, int length)
{
  const int mid = length - length / 2;
  if(i < mid)
    return i * 2;
  else
    return (i - mid) * 2 + 1;
}

template <typename T>
constexpr void deinterleave(T* arr, int length)
{
  if(length <= 1)
    return;

  for(int i = 1; i < length; i++)
  {
    int j = source_index(i, length);

    while(j < i)
    {
      j = source_index(j, length);
    }

    std::swap(arr[i], arr[j]);
  }
}

template <typename T>
struct is_vector_ish : std::false_type
{
};
template <avnd::vector_ish T>
  requires(!avnd::string_ish<T>)
struct is_vector_ish<T> : std::true_type
{
};

template <typename T>
struct is_map_ish : std::false_type
{
};
template <avnd::map_ish T>
struct is_map_ish<T> : std::true_type
{
};

template <typename T>
concept int_compatible = std::is_constructible_v<T, int> && std::is_arithmetic_v<T>;

template <typename T>
concept float_compatible = std::is_constructible_v<T, float> && std::is_arithmetic_v<T>;

template <typename T>
concept double_compatible
    = std::is_constructible_v<T, double> && std::is_arithmetic_v<T>;

template <template <typename...> typename Pred, typename T>
struct predicate_vector : std::false_type
{
  using value_type = void;
};

template <template <typename...> typename Pred, typename T>
  requires Pred<typename T::value_type>::value
struct predicate_vector<Pred, T>
    : std::integral_constant<bool, Pred<typename T::value_type>::value>
{
  using value_type = std::conditional_t<
      Pred<typename T::value_type>::value, typename T::value_type, void>;
};

template <template <typename...> typename Pred, typename T>
struct predicate_map : std::false_type
{
  using value_type = void;
};

template <template <typename...> typename Pred, typename T>
  requires Pred<typename T::mapped_type>::value
struct predicate_map<Pred, T>
    : std::integral_constant<bool, Pred<typename T::mapped_type>::value>
{
  using value_type = std::conditional_t<
      Pred<typename T::mapped_type>::value, typename T::mapped_type, void>;
};

// Used to lookup types similar to ossia's in variants
template <typename T>
using is_float = std::is_same<float, T>;
// FIXME find better ways
template <typename T>
using is_vec2f = std::integral_constant<bool, requires(T t) {
  T{0.f, 0.f};
} && sizeof(T) == 2 * sizeof(float)>;
template <typename T>
using is_vec3f = std::integral_constant<bool, requires(T t) {
  T{0.f, 0.f, 0.f};
} && sizeof(T) == 3 * sizeof(float)>;
template <typename T>
using is_vec4f = std::integral_constant<bool, requires(T t) {
  T{0.f, 0.f, 0.f, 0.f};
} && sizeof(T) == 4 * sizeof(float)>;
template <typename T>
using is_vecNf = std::integral_constant<bool, avnd::vector_v_strict<T, float>>;
template <typename T>
using is_vec2d = std::integral_constant<bool, requires(T t) {
  T{0., 0.};
} && sizeof(T) == 2 * sizeof(double)>;
template <typename T>
using is_vec3d = std::integral_constant<bool, requires(T t) {
  T{0., 0., 0.};
} && sizeof(T) == 3 * sizeof(double)>;
template <typename T>
using is_vec4d = std::integral_constant<bool, requires(T t) {
  T{0., 0., 0., 0.};
} && sizeof(T) == 4 * sizeof(double)>;
template <typename T>
using is_vecNd = std::integral_constant<bool, avnd::vector_v_strict<T, double>>;
template <typename T>
using is_int = std::is_same<int, T>;
template <typename T>
using is_large_enough_int = std::integral_constant<
    bool, std::is_integral_v<T> && std::is_signed_v<T> && sizeof(T) >= 4>;
template <typename T>
using is_string = std::is_same<std::string, T>;
template <typename T>
using is_owning_string = std::bool_constant<avnd::string_ish<T>&& requires(
    T& t, const char* data, std::size_t size) { t.assign(data, size); }>;
template <typename T>
using is_bool = std::is_same<bool, T>;
template <typename T>
using is_variant
    = std::integral_constant<bool, avnd::variant_ish<T> || avnd::type_wrapper<T>>;

// Exclude string-ish stuff
template <typename T>
using is_number
    = std::conjunction<std::is_arithmetic<T>, std::negation<std::is_same<T, char>>>;
template <typename T>
using is_number_vector = predicate_vector<is_number, T>;

// to lookup vector<T>'s that match an std::vector<ossia::value> closely
template <typename T>
using is_fp_vector = predicate_vector<std::is_floating_point, T>;

template <typename T>
using is_float_vector = predicate_vector<is_float, T>;
template <typename T>
using is_int_vector = predicate_vector<is_int, T>;
template <typename T>
using is_vec2f_vector = predicate_vector<is_vec2f, T>;
template <typename T>
using is_vec3f_vector = predicate_vector<is_vec3f, T>;
template <typename T>
using is_vec4f_vector = predicate_vector<is_vec4f, T>;
template <typename T>
using is_vecNf_vector = predicate_vector<is_vecNf, T>;
template <typename T>
using is_vec2d_vector = predicate_vector<is_vec2d, T>;
template <typename T>
using is_vec3d_vector = predicate_vector<is_vec3d, T>;
template <typename T>
using is_vec4d_vector = predicate_vector<is_vec4d, T>;
template <typename T>
using is_vecNd_vector = predicate_vector<is_vecNd, T>;
template <typename T>
using is_large_enough_int_vector = predicate_vector<is_large_enough_int, T>;
template <typename T>
using is_string_vector = predicate_vector<is_string, T>;
template <typename T>
using is_owning_string_vector = predicate_vector<is_owning_string, T>;
template <typename T>
using is_bool_vector = predicate_vector<is_bool, T>;
template <typename T>
using is_monostate_vector = predicate_vector<std::is_empty, T>;
template <typename T>
using is_variant_vector = predicate_vector<is_variant, T>;
template <typename T>
using is_variant_map = predicate_map<is_variant, T>; //FIXME
template <typename T>
using is_variant_list_vector = predicate_vector<is_variant_vector, T>;
template <typename T>
using is_variant_map_vector = predicate_vector<is_variant_map, T>;

template <typename T>
struct is_vector_v_ish : std::false_type
{
  using value_type = void;
};

template <>
struct is_vector_v_ish<std::string> : std::false_type
{
  using value_type = void;
};

template <typename T>
  requires avnd::vector_v_ish<T, float>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = float;
};
template <typename T>
  requires avnd::vector_v_ish<T, double>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = double;
};
template <typename T>
  requires avnd::vector_v_ish<T, int8_t>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = int8_t;
};
template <typename T>
  requires avnd::vector_v_ish<T, int16_t>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = int16_t;
};
template <typename T>
  requires avnd::vector_v_ish<T, int32_t>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = int32_t;
};
template <typename T>
  requires avnd::vector_v_ish<T, int64_t>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = int64_t;
};
template <typename T>
  requires avnd::vector_v_ish<T, uint8_t>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = uint8_t;
};
template <typename T>
  requires avnd::vector_v_ish<T, uint16_t>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = uint16_t;
};
template <typename T>
  requires avnd::vector_v_ish<T, uint32_t>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = uint32_t;
};
template <typename T>
  requires avnd::vector_v_ish<T, uint64_t>
struct is_vector_v_ish<T> : std::true_type
{
  using value_type = uint64_t;
};

struct from_ossia_value_impl
{
  template <typename F>
  bool from_vector(const ossia::value& src, F& f)
  {
    if(auto ptr = src.target<ossia::value_map_type>())
    {
      const auto& v = *ptr;

      auto it = v.begin();
      avnd::pfr::for_each_field(f, [&](auto& f) {
        if(it != v.end())
        {
          from_ossia_value_impl{}(it->second, f);
          it++;
        }
      });
      return true;
    }
    else if(auto ptr = src.target<std::vector<ossia::value>>())
    {
      const auto& v = *ptr;

      int k = 0;
      avnd::pfr::for_each_field(f, [&](auto& f) {
        if(k < v.size())
          from_ossia_value_impl{}(v[k++], f);
      });
      return true;
    }
    else if(auto ptr = src.target<ossia::vec2f>())
    {
      const auto& v = *ptr;

      int k = 0;
      avnd::pfr::for_each_field(f, [&](auto& f) {
        if(k < v.size())
          from_ossia_value_impl{}(v[k++], f);
      });
      return true;
    }
    else if(auto ptr = src.target<ossia::vec3f>())
    {
      const auto& v = *ptr;

      int k = 0;
      avnd::pfr::for_each_field(f, [&](auto& f) {
        if(k < v.size())
          from_ossia_value_impl{}(v[k++], f);
      });
      return true;
    }
    else if(auto ptr = src.target<ossia::vec4f>())
    {
      const auto& v = *ptr;

      int k = 0;
      avnd::pfr::for_each_field(f, [&](auto& f) {
        if(k < v.size())
          from_ossia_value_impl{}(v[k++], f);
      });
      return true;
    }
    else
    {
      return false;
    }
  }

  template <typename F>
    requires(std::is_aggregate_v<F> && !avnd::tensor_like<F>)
  bool operator()(const ossia::value& src, F& dst)
  {
    constexpr int sz = avnd::pfr::tuple_size_v<F>;
    if constexpr(avnd::vecf_compatible<F>())
    {
      // A struct with 2/3/4 float fields AND field names is serialized as a
      // value_map by to_ossia_value_impl (the field-names branch wins there);
      // ossia::convert<vecNf>(map) returns zeroes, so route maps through the
      // field-order decoder instead of the vecNf shortcut.
      if(src.get_type() == ossia::val_type::MAP)
        return from_vector(src, dst);
      if constexpr(sz == 2)
      {
        auto [x, y] = ossia::convert<ossia::vec2f>(src);
        dst = {x, y};
        return true;
      }
      else if constexpr(sz == 3)
      {
        auto [x, y, z] = ossia::convert<ossia::vec3f>(src);
        dst = {x, y, z};
        return true;
      }
      else if constexpr(sz == 4)
      {
        auto [x, y, z, w] = ossia::convert<ossia::vec4f>(src);
        dst = {x, y, z, w};
        return true;
      }
      else
      {
        return from_vector(src, dst);
      }
    }
    else
    {
      return from_vector(src, dst);
    }
  }

  template <typename F>
    requires(avnd::optional_ish<F>)
  bool operator()(const ossia::value& src, F& dst)
  {
    dst = F{std::in_place};
    return true;
  }

  template <typename F>
    requires(std::is_integral_v<F>)
  bool operator()(const ossia::value& src, F& f)
  {
    f = ossia::convert<int>(src);
    return true;
  }

  template <typename F>
    requires(std::is_floating_point_v<F>)
  bool operator()(const ossia::value& src, F& f)
  {
    f = ossia::convert<float>(src);
    return true;
  }

  bool operator()(const ossia::value& src, bool& f)
  {
    f = ossia::convert<bool>(src);
    return true;
  }

  bool operator()(const ossia::value& src, std::vector<bool>::reference f)
  {
    f = ossia::convert<bool>(src);
    return true;
  }

  template <avnd::string_ish T>
    requires is_owning_string<T>::value
  bool operator()(const ossia::value& src, T& f)
  {
    if(auto str = src.target<std::string>())
      f.assign(str->data(), str->size());
    else
    {
      auto converted = ossia::convert<std::string>(src);
      f.assign(converted.data(), converted.size());
    }
    return true;
  }

  template <typename T1, typename T2>
  bool operator()(const ossia::value& src, std::pair<T1, T2>& f)
  {
    if(auto vec = src.target<std::vector<ossia::value>>(); vec && vec->size() >= 2)
    {
      (*this)((*vec)[0], f.first);
      (*this)((*vec)[1], f.second);
      return true;
    }
    else
    {
      if(auto vec = ossia::convert<std::vector<ossia::value>>(src); vec.size() >= 2)
      {
        (*this)(vec[0], f.first);
        (*this)(vec[1], f.second);
      }
      return false;
    }
  }

  template <typename... T>
  bool operator()(const ossia::value& src, ossia::value& f)
  {
    // Used in cases where we have e.g. a tuple<int, ossia::value>
    f = src;
    return true;
  }

  template <typename... T>
  bool operator()(const ossia::value& src, std::tuple<T...>& f)
  {
    if(auto vec = src.target<std::vector<ossia::value>>();
       vec && vec->size() >= sizeof...(T))
    {
      [this, vec, &f]<std::size_t... I>(std::index_sequence<I...>) {
        ((*this)((*vec)[I], std::get<I>(f)), ...);
      }(std::make_index_sequence<sizeof...(T)>{});
      return true;
    }
    else
    {
      if(auto vec = ossia::convert<std::vector<ossia::value>>(src); vec.size() >= 2)
      {
        [this, vec, &f]<std::size_t... I>(std::index_sequence<I...>) {
          ((*this)(vec[I], std::get<I>(f)), ...);
        }(std::make_index_sequence<sizeof...(T)>{});
        return true;
      }
      return false;
    }
  }

  template <
      template <typename> typename Pred, typename Internal,
      template <typename...> typename T, typename... Args>
  bool assign_if_matches_predicate(const ossia::value& src, T<Args...>& f)
  {
    using namespace boost::mp11;
    using index = mp_find_if<T<Args...>, Pred>;
    if constexpr(!std::is_same_v<index, mp_size<T<Args...>>>)
    {
      using type = mp_at<T<Args...>, index>;
      f = (type)*src.target<Internal>();
      return true;
    }
    else
    {
      return false;
    }
  }

  template <typename Selected, typename Variant, typename Convert>
  void assign_variant(Variant& dst, Convert&& convert)
  {
    // Keep an active owning string's allocator and capacity, and a map's
    // allocator and reserved buckets. ADL supports std and boost variants.
    bool assigned = false;
    if(!dst.valueless_by_exception())
      visit([&](auto& current) {
        if constexpr(std::is_same_v<std::remove_cvref_t<decltype(current)>, Selected>)
        {
          convert(current);
          assigned = true;
        }
      }, dst);
    if(!assigned)
    {
      Selected next;
      convert(next);
      dst = std::move(next);
    }
  }

#define CHECK_PREDICATE(Pred)                              \
  typedef boost::mp11::mp_find_if<T<Args...>, Pred> index; \
  (!std::is_same_v<index, sz>)

#define APPLY_VEC_PREDICATE                                 \
  {                                                         \
    using var_type = boost::mp11::mp_at<T<Args...>, index>; \
    var_type t;                                             \
    t.resize(srclist.size());                               \
    for(std::size_t k = 0; k < srclist.size(); k++)         \
      (*this)(srclist[k], t[k]);                            \
    f = std::move(t);                                       \
    return true;                                            \
  }

#define APPLY_MAP_PREDICATE                                             \
  {                                                                     \
    using var_type = boost::mp11::mp_at<T<Args...>, index>;             \
    assign_variant<var_type>(f, [&](var_type& t) { (*this)(src, t); }); \
    return true;                                                        \
  }

  template <template <typename...> typename T, typename... Args>
  bool variant_assign_vec_to_closest_value_type(
      ossia::val_type type, const std::vector<ossia::value>& srclist, T<Args...>& f)
  {
    using sz = boost::mp11::mp_size<T<Args...>>;
    switch(type)
    {
      case ossia::val_type::FLOAT: {
        // We likely have a std::vector<ossia::value> where the values are floats.
        // If there's a std::vector<float> type in the variant we use it in priority
        // If there's a std::vector<float-ish> type in the variant we use it
        // Otherwise we can downgrade to any number-like type
        if constexpr(CHECK_PREDICATE(is_float_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_fp_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_number_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else
          return false;
        break;
      }
      case ossia::val_type::INT: {
        if constexpr(CHECK_PREDICATE(is_int_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_large_enough_int_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_number_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else
          return false;
        break;
      }
      case ossia::val_type::VEC2F: {
        if constexpr(CHECK_PREDICATE(is_vec2f_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vec2d_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vecNf_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vecNd_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else // FIXME maybe if the type has a generic assignable variant-ihs data type?
          // FIXME or something like a matrix type, e.g. vector<vector<float>> ?
          return false;
        break;
      }
      case ossia::val_type::VEC3F: {
        if constexpr(CHECK_PREDICATE(is_vec3f_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vec3d_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vecNf_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vecNd_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else // FIXME maybe if the type has a generic assignable variant-ihs data type?
          return false;
        break;
      }
      case ossia::val_type::VEC4F: {
        if constexpr(CHECK_PREDICATE(is_vec4f_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vec4d_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vecNf_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_vecNd_vector))
          APPLY_VEC_PREDICATE

        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else // FIXME maybe if the type has a generic assignable variant-ihs data type?
          return false;
        break;
      }
      case ossia::val_type::IMPULSE: {
        // FIXME bitset?
        if constexpr(CHECK_PREDICATE(is_monostate_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else
          return false;
        break;
      }
      case ossia::val_type::BOOL: {
        // FIXME bitset?
        if constexpr(CHECK_PREDICATE(is_bool_vector))
          APPLY_VEC_PREDICATE

        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else
          return false;
        break;
      }
      case ossia::val_type::STRING: {
        // FIXME bitset?
        if constexpr(CHECK_PREDICATE(is_string_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_owning_string_vector))
          APPLY_VEC_PREDICATE

        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else
          return false;
        break;
      }
      case ossia::val_type::LIST: {
        // FIXME bitset?
        if constexpr(CHECK_PREDICATE(is_variant_list_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else
          return false;
        break;
      }
      case ossia::val_type::MAP: {
        // FIXME bitset?
        if constexpr(CHECK_PREDICATE(is_variant_map_vector))
          APPLY_VEC_PREDICATE
        else if constexpr(CHECK_PREDICATE(is_variant_vector))
          APPLY_VEC_PREDICATE
        else
          return false;
        break;
      }
      default:
        break;
    }

    /*
    // FIXME If Args... has a type which looks like a vector of variants...
    using namespace boost::mp11;
    using index = mp_find_if<T<Args...>, Pred>;
    if constexpr(!std::is_same_v<index, mp_size<T<Args...>>>)
    {
      using type = mp_at<T<Args...>, index>;

      type t;
      (*this)(src, t);
      f = std::move(t);

      return true;
    }
    else
    {
      return false;
    }
    */
  }

  bool operator()(const ossia::value& src, avnd::type_wrapper auto& f)
  {
    auto& [obj] = f;
    return (*this)(src, obj);
  }

  template <template <typename...> typename T, typename... Args>
    requires avnd::variant_ish<T<Args...>>
  bool operator()(const ossia::value& src, T<Args...>& f)
  {
    using sz = boost::mp11::mp_size<T<Args...>>;
    using namespace boost::mp11;
    switch(src.get_type())
    {
      // std::monostate for NONE?
      default:
        break;
      case ossia::val_type::FLOAT: {
        if constexpr(std::is_constructible_v<T<Args...>, float>)
        {
          f = *src.target<float>();
          return true;
        }
        else if constexpr(std::is_constructible_v<T<Args...>, double>)
        {
          f = (double)*src.target<float>();
          return true;
        }
        else
        {
          return assign_if_matches_predicate<std::is_integral, float>(src, f);
        }
        break;
      }
      case ossia::val_type::INT: {
        if constexpr(std::is_constructible_v<T<Args...>, int>)
        {
          f = *src.target<int>();
          return true;
        }
        else
        {
          if(assign_if_matches_predicate<std::is_integral, int>(src, f))
            return true;
          else if(assign_if_matches_predicate<std::is_floating_point, int>(src, f))
            return true;
          else
            return false;
        }
        break;
      }
      case ossia::val_type::VEC2F: {
        // FIXME If Args... has a type which looks like a vector of float...
        auto& srclist = *src.target<ossia::vec2f>();
        if constexpr(CHECK_PREDICATE(is_vector_ish))
          APPLY_VEC_PREDICATE
        break;
      }
      case ossia::val_type::VEC3F: {
        auto& srclist = *src.target<ossia::vec3f>();
        if constexpr(CHECK_PREDICATE(is_vector_ish))
          APPLY_VEC_PREDICATE
        break;
      }
      case ossia::val_type::VEC4F: {
        auto& srclist = *src.target<ossia::vec4f>();
        if constexpr(CHECK_PREDICATE(is_vector_ish))
          APPLY_VEC_PREDICATE
        break;
      }
      case ossia::val_type::IMPULSE: {
        f = {};
        break;
      }
      case ossia::val_type::BOOL: {
        if constexpr(std::is_constructible_v<T<Args...>, bool>)
        {
          f = *src.target<bool>();
          return true;
        }
        else
        {
          if(assign_if_matches_predicate<std::is_integral, bool>(src, f))
            return true;
          else if(assign_if_matches_predicate<std::is_floating_point, bool>(src, f))
            return true;
          else
            return false;
        }
        break;
      }
      case ossia::val_type::STRING: {
        if constexpr(std::is_constructible_v<T<Args...>, std::string>)
        {
          f = *src.target<std::string>();
          return true;
        }
        else if constexpr(CHECK_PREDICATE(is_owning_string))
        {
          using string_type = mp_at<T<Args...>, index>;
          assign_variant<string_type>(f, [&](string_type& str) { (*this)(src, str); });
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::LIST: {
        // Input: a ossia::value which is a std::vector<ossia::value>
        // Output: std::variant<A, B, ...>
        // We need to find the variant member which is the closest to what we have
        // 1. If it's an empty ossia list: take the first one, it doesn't matter
        //    as we have no further information on the content.
        auto& srclist = *src.target<std::vector<ossia::value>>();
        if(srclist.empty())
        {
          if constexpr(CHECK_PREDICATE(is_vector_ish))
            APPLY_VEC_PREDICATE
          // FIXME else if(assign_if_matches_predicate_vec<is_vector_v_ish>(src, f))
          // FIXME   return true;
          else
            return false;
        }
        else
        {
          // Use the first 8 elements as a hint:
          // if they're all the same type we assume the rest follows
          ossia::val_type vtype = srclist.front().get_type();
          bool different_types = false;
          for(std::size_t i = 1; i < std::min(std::size_t(8), srclist.size()); i++)
          {
            auto t = srclist[i].get_type();
            if(t != vtype)
            {
              different_types = true;
              break;
            }
          }
          if(different_types)
          {
            if constexpr(CHECK_PREDICATE(is_vector_ish))
              APPLY_VEC_PREDICATE
            else
              return false;
          }
          else
          {
            return variant_assign_vec_to_closest_value_type(vtype, srclist, f);
          }
        }
        // if(variant_assign_if_matches_predicate_vec<is_vector_ish>(src, f))
        //   return true;
        // FIXME else if(assign_if_matches_predicate_vec<is_vector_v_ish>(src, f))
        // FIXME   return true;
        // else
        //   return false;
        break;
      }
      case ossia::val_type::MAP: {
        // FIXME do the specific cases, e.g. map<string, int>, etc
        if constexpr(CHECK_PREDICATE(is_map_ish))
          APPLY_MAP_PREDICATE
        else
          return false;
        break;
      }
    }
    return false;
  }

  template <avnd::list_ish T>
    requires(!avnd::string_ish<T> && !avnd::vector_ish<T>)
  bool operator()(const ossia::value& src, T& f)
  {
    switch(src.get_type())
    {
      case ossia::val_type::FLOAT: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.push_back(*src.target<float>());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }

      case ossia::val_type::INT: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.push_back(*src.target<int>());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }

      case ossia::val_type::BOOL: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.push_back(*src.target<bool>() ? 1 : 0);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC2F: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          ossia::vec2f v = *src.target<ossia::vec2f>();
          f.clear();
          for(auto& val : v)
            f.push_back(val);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC3F: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          ossia::vec3f v = *src.target<ossia::vec3f>();
          f.clear();
          for(auto& val : v)
            f.push_back(val);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC4F: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          ossia::vec4f v = *src.target<ossia::vec4f>();
          f.clear();
          for(auto& val : v)
            f.push_back(val);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::LIST: {
        const std::vector<ossia::value>& vl = *src.target<std::vector<ossia::value>>();
        f.clear();
        for(auto& val : vl)
        {
          typename T::value_type res;
          (*this)(val, res);
          f.push_back(std::move(res));
        }
        return true;
        break;
      }
      default:
        return false;
        break;
    }
  }
  //! Fixed-capacity containers keep the first elements of a vecNf
  template <typename T, std::size_t N>
  static void assign_clamped(T& f, const std::array<float, N>& v)
  {
    std::size_t n = N;
    if constexpr(requires { T::static_capacity; })
      n = std::min(n, std::size_t(T::static_capacity));
    f.assign(v.begin(), v.begin() + n);
  }

  template <avnd::vector_ish T>
    requires(!avnd::string_ish<T>)
  bool operator()(const ossia::value& src, T& f)
  {
    switch(src.get_type())
    {
      case ossia::val_type::FLOAT: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.push_back(*src.target<float>());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }

      case ossia::val_type::INT: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.push_back(*src.target<int>());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }

      case ossia::val_type::BOOL: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.push_back(*src.target<bool>() ? 1 : 0);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }

      case ossia::val_type::VEC2F: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          ossia::vec2f v = *src.target<ossia::vec2f>();
          assign_clamped(f, v);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC3F: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          ossia::vec3f v = *src.target<ossia::vec3f>();
          assign_clamped(f, v);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC4F: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          ossia::vec4f v = *src.target<ossia::vec4f>();
          assign_clamped(f, v);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::LIST: {
        const std::vector<ossia::value>& vl = *src.target<std::vector<ossia::value>>();
        std::size_t n = vl.size();
        // Fixed-capacity containers keep their first elements
        if constexpr(requires { T::static_capacity; })
          n = std::min(n, std::size_t(T::static_capacity));
        f.resize(n);
        for(std::size_t i = 0; i < n; i++)
          (*this)(vl[i], f[i]);
        return true;
        break;
      }
      default:
        return false;
        break;
    }
  }

  template <std::size_t N, typename T>
  bool from_array(const ossia::value& src, T& f)
  {
    using value_type
        = std::remove_const_t<std::remove_reference_t<std::decay_t<decltype(f[0])>>>;
    switch(src.get_type())
    {
      case ossia::val_type::VEC2F: {
        if constexpr(float_compatible<value_type>)
        {
          ossia::vec2f v = *src.target<ossia::vec2f>();
          for(int i = 0, n = std::min(std::size_t(2), N); i < n; i++)
            f[i] = v[i];
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC3F: {
        if constexpr(float_compatible<value_type>)
        {
          ossia::vec3f v = *src.target<ossia::vec3f>();
          for(int i = 0, n = std::min(std::size_t(3), N); i < n; i++)
            f[i] = v[i];
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC4F: {
        if constexpr(float_compatible<value_type>)
        {
          ossia::vec4f v = *src.target<ossia::vec4f>();
          for(int i = 0, n = std::min(std::size_t(4), N); i < n; i++)
            f[i] = v[i];
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::LIST: {
        const std::vector<ossia::value>& vl = *src.target<std::vector<ossia::value>>();
        for(int i = 0, n = std::min(vl.size(), N); i < n; i++)
          (*this)(vl[i], f[i]);
        return true;
        break;
      }
      default:
        return false;
        break;
    }
  }

  template <std::size_t N, typename T>
  bool operator()(const ossia::value& src, T (&f)[N])
  {
    return from_array<N>(src, f);
  }

  template <
      template <typename, std::size_t, typename...> typename T, typename Val,
      std::size_t N>
    requires avnd::array_ish<T<Val, N>, N> && (!avnd::string_ish<T<Val, N>>)
             && (!avnd::vector_ish<T<Val, N>>)
  bool operator()(const ossia::value& src, T<Val, N>& f)
  {
    return from_array<N>(src, f);
  }

  template <template <std::size_t, typename...> typename T, std::size_t N>
    requires avnd::array_ish<T<N>, N> && (!avnd::string_ish<T<N>>)
             && (!avnd::vector_ish<T<N>>) && (!avnd::bitset_ish<T<N>>)
  bool operator()(const ossia::value& src, T<N>& f)
  {
    return from_array<N>(src, f);
  }

  bool operator()(const ossia::value& src, avnd::bitset_ish auto& f)
  {
    auto vec = src.target<std::vector<ossia::value>>();
    if(!vec)
      return false;

    if constexpr(requires { f.resize(123); })
    {
      f.resize(vec->size());
    }

    f.reset();
    for(int i = 0; i < std::min(f.size(), vec->size()); i++)
    {
      f.set(i, ossia::convert<bool>((*vec)[i]));
    }
    return true;
  }

  template <avnd::set_ish T>
  bool operator()(const ossia::value& src, T& f)
  {
    switch(src.get_type())
    {
      case ossia::val_type::FLOAT: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.insert(*src.target<float>());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }

      case ossia::val_type::INT: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.insert(*src.target<int>());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }

      case ossia::val_type::BOOL: {
        if constexpr(float_compatible<typename T::value_type>)
        {
          f.clear();
          f.insert(*src.target<bool>() ? 1 : 0);
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC2F: {
        if constexpr(std::is_constructible_v<typename T::value_type, float>)
        {
          ossia::vec2f v = *src.target<ossia::vec2f>();
          f.clear();
          f.insert(v.begin(), v.end());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC3F: {
        if constexpr(std::is_constructible_v<typename T::value_type, float>)
        {
          ossia::vec3f v = *src.target<ossia::vec3f>();
          f.clear();
          f.insert(v.begin(), v.end());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::VEC4F: {
        if constexpr(std::is_constructible_v<typename T::value_type, float>)
        {
          ossia::vec4f v = *src.target<ossia::vec4f>();
          f.clear();
          f.insert(v.begin(), v.end());
          return true;
        }
        else
        {
          return false;
        }
        break;
      }
      case ossia::val_type::LIST: {
        const std::vector<ossia::value>& vl = *src.target<std::vector<ossia::value>>();

        f.clear();
        if_possible(f.reserve(vl.size()));

        for(int i = 0, n = vl.size(); i < n; i++)
        {
          typename T::value_type val;

          (*this)(vl[i], val);

          f.insert(std::move(val));
        }
        return true;
        break;
      }
      default:
        return false;
        break;
    }
  }

  template <avnd::map_ish T>
  bool operator()(const ossia::value& src, T& f)
  {
    if(auto ptr = src.target<ossia::value_map_type>())
    {
      const ossia::value_map_type& v = *ptr;

      f.clear();
      if constexpr(requires {
                     f.bucket_count();
                     f.max_load_factor();
                   })
      {
        if(v.size() > f.bucket_count() * f.max_load_factor())
          f.reserve(v.size());
      }
      else
      {
        if_possible(f.reserve(v.size()));
      }

      for(auto& [key, val] : v)
      {
        using target_key_type = typename T::key_type;
        using target_value_type = typename T::mapped_type;
        if constexpr(
            avnd::string_ish<target_key_type>
            && std::is_constructible_v<target_key_type, std::string_view>)
        {
          target_value_type map_v{};
          from_ossia_value_impl{}(val, map_v);
          f.emplace(std::string_view{key}, std::move(map_v));
        }
        else if constexpr(std::is_constructible_v<target_key_type, std::string>)
        {
          target_value_type map_v{};
          from_ossia_value_impl{}(val, map_v);

          f.emplace(key, std::move(map_v));
        }
        else
        {
          // Try to convert the map key
          target_key_type map_k{};
          from_ossia_value_impl{}(key, map_k);

          target_value_type map_v{};
          from_ossia_value_impl{}(val, map_v);

          f.emplace(std::move(map_k), std::move(map_v));
        }
      }

      return true;
    }
    else if(auto ptr = src.target<std::vector<ossia::value>>())
    {
      const std::vector<ossia::value>& v = *ptr;

      f.clear();
      if_possible(f.reserve(v.size()));

      for(auto& subv : v)
      {
        if(auto sub = subv.target<std::vector<ossia::value>>())
        {
          const std::vector<ossia::value>& vv = *sub;
          if(vv.size() == 2)
          {
            typename T::key_type map_k;
            from_ossia_value_impl{}(vv[0], map_k);

            typename T::mapped_type map_v;
            from_ossia_value_impl{}(vv[1], map_v);

            f.emplace(std::move(map_k), std::move(map_v));
          }
        }
      }

      return true;
    }
    else
    {
      return false;
    }
  }
  /*
    template<typename T>
    requires requires (T t) { t = 0.f; }
    void operator()(const ossia::value& src, T (&f)[2])
    { val = ossia::vec2f{f[0], f[1]}; }

  template<typename T>
  requires requires (T t) { t = 0.1f; }
  void operator()(const ossia::value& src, T (&f)[3])
  { val = ossia::vec3f{f[0], f[1], f[2]}; }

  template<typename T>
  requires requires (T t) { t = 0.1f; }
  void operator()(const ossia::value& src, T (&f)[4])
  { val = ossia::vec4f{f[0], f[1], f[2], f[3]}; }

  void operator()(const auto& f)
  {
    val = f;
  }*/
#undef CHECK_PREDICATE
#undef APPLY_VEC_PREDICATE
#undef APPLY_MAP_PREDICATE
};

template <typename T>
bool from_ossia_value_rec(const ossia::value& src, T& dst)
{
  return from_ossia_value_impl{}(src, dst);
}

template <typename T>
  requires(std::is_aggregate_v<T> && !avnd::tensor_like<T> && !avnd::grid_value_ish<T>)
bool from_ossia_value(const ossia::value& src, T& dst)
{
  using type = std::decay_t<T>;
  static_assert(!avnd::type_wrapper<T>);
  constexpr int sz = avnd::pfr::tuple_size_v<T>;
  if constexpr(sz == 0)
  {
    // Impulse case, nothing to do
    // FIXME unless we have an optional parameter !
    return true;
  }
  else if constexpr(avnd::vecf_compatible<type>())
  {
    // See from_ossia_value_impl: a named all-float struct arrives as a
    // value_map when produced by a nested context; decode it by field order
    // instead of ossia::convert<vecNf>(map) which returns zeroes.
    if(src.get_type() == ossia::val_type::MAP)
      return from_ossia_value_rec(src, dst);
    if constexpr(sz == 2)
    {
      auto [x, y] = ossia::convert<ossia::vec2f>(src);
      dst = {x, y};
      return true;
    }
    else if constexpr(sz == 3)
    {
      auto [x, y, z] = ossia::convert<ossia::vec3f>(src);
      dst = {x, y, z};
      return true;
    }
    else if constexpr(sz == 4)
    {
      auto [x, y, z, w] = ossia::convert<ossia::vec4f>(src);
      dst = {x, y, z, w};
      return true;
    }
    else
    {
      return from_ossia_value_rec(src, dst);
    }
  }
  else
  {
    return from_ossia_value_rec(src, dst);
  }
}

//! A grid is {value, unit}, or {value, unit, offset}. A plain number (a
//! cable, an OSC message) is seconds, unit 0.
// A scalar denotes seconds. A flat pair is one chooser, including when
// encoded as a LIST rather than a vector. Only grids have an offset.
inline std::optional<ossia::vec3f> chooser_value(const ossia::value& src, bool grid) noexcept
{
  ossia::vec3f v{};
  if(auto* pair = src.target<ossia::vec2f>())
    v = {(*pair)[0], (*pair)[1], 0.f};
  else if(auto* triple = src.target<ossia::vec3f>(); grid && triple)
    v = *triple;
  else if(auto* list = src.target<std::vector<ossia::value>>())
  {
    if(list->size() != 2 && !(grid && list->size() == 3))
      return {};
    for(std::size_t i = 0; i < list->size(); ++i)
    {
      const auto& item = (*list)[i];
      if(!item.target<int>() && !item.target<float>() && !item.target<bool>())
        return {};
      v[i] = ossia::convert<float>(item);
    }
  }
  else if(src.target<int>() || src.target<float>() || src.target<bool>())
    v[0] = ossia::convert<float>(src);
  else
    return {};
  if(!ossia::safe_isfinite(v[0]) || !ossia::safe_isfinite(v[1]) || !ossia::safe_isfinite(v[2]))
    return {};
  return v;
}

template <avnd::grid_value_ish T>
inline bool from_ossia_value(const ossia::value& src, T& dst)
{
  const auto v = chooser_value(src, true);
  if(!v || (*v)[1] <= -1.5f || (*v)[1] >= 3.5f)
    return false;
  dst.value = (*v)[0];
  dst.unit = decltype(dst.unit)(int(std::lround((*v)[1])));
  dst.offset = (*v)[2];
  return true;
}

template <std::integral T>
OSSIA_INLINE bool from_ossia_value(const ossia::value& src, T& dst)
{
  dst = ossia::convert<int>(src);
  return true;
}
template <std::floating_point T>
OSSIA_INLINE bool from_ossia_value(const ossia::value& src, T& dst)
{
  dst = ossia::convert<float>(src);
  return true;
}
template <avnd::string_ish T>
OSSIA_INLINE bool from_ossia_value(const ossia::value& src, T& dst)
{
  if constexpr(is_owning_string<T>::value)
    return from_ossia_value_impl{}(src, dst);
  else
    dst = ossia::convert<std::string>(src);
  return true;
}

OSSIA_INLINE bool from_ossia_value(const ossia::value& src, std::string_view& dst)
{
  auto str = src.target<std::string>();
  if(!str)
  {
    dst = {};
    return false;
  }
  dst = *str; // FIXME make sure that the ossia::value always outlive this
  return true;
}

inline bool from_ossia_value(const ossia::value& src, const char*& dst)
{
  if(auto p = src.target<std::string>())
  {
    dst = p->data();
    return true;
  }
  else
  {
    dst = "";
    return false;
  }
}

inline bool from_ossia_value(const ossia::value& src, std::string& dst)
{
  if(auto p = src.target<std::string>())
  {
    dst = *p;
    return true;
  }
  else
  {
    dst = ossia::convert<std::string>(src);
    return false;
  }
}

template <
    template <typename, std::size_t, typename...> typename T, typename Val,
    std::size_t N>
  requires avnd::array_ish<T<Val, N>, N> && (!avnd::string_ish<T<Val, N>>)
bool from_ossia_value(const ossia::value& src, T<Val, N>& dst)
{
  return from_ossia_value_impl{}(src, dst);
}

template <template <std::size_t, typename...> typename T, std::size_t N>
  requires avnd::array_ish<T<N>, N> && (!avnd::string_ish<T<N>>)
bool from_ossia_value(const ossia::value& src, T<N>& dst)
{
  return from_ossia_value_impl{}(src, dst);
}

template <typename T>
  requires(
      !avnd::type_wrapper<T> && !avnd::string_ish<T>
      && (avnd::variant_ish<T> || avnd::set_ish<T> || avnd::map_ish<T>
          || avnd::bitset_ish<T> || avnd::pair_ish<T> || avnd::tuple_ish<T>
          || avnd::iterable_ish<T> || (avnd::vector_ish<T> && !avnd::string_ish<T>)))
bool from_ossia_value(const ossia::value& src, T& dst)
{
  return from_ossia_value_impl{}(src, dst);
}
namespace detail
{
inline bool
contains_value(const std::vector<ossia::value>& values, const ossia::value* target);
inline bool
contains_value(const ossia::value_map_type& values, const ossia::value* target);

inline bool contains_value(const ossia::value& value, const ossia::value* target)
{
  if(&value == target)
    return true;
  if(auto list = value.target<std::vector<ossia::value>>())
    return contains_value(*list, target);
  if(auto map = value.target<ossia::value_map_type>())
    return contains_value(*map, target);
  return false;
}

inline bool
contains_value(const std::vector<ossia::value>& values, const ossia::value* target)
{
  return std::ranges::any_of(
      values, [target](const auto& value) { return contains_value(value, target); });
}

inline bool
contains_value(const ossia::value_map_type& values, const ossia::value* target)
{
  return std::ranges::any_of(values, [target](const auto& entry) {
    return contains_value(entry.second, target);
  });
}

template <typename Container>
inline bool contains_container(const ossia::value& value, const Container* target)
{
  if(auto container = value.target<Container>(); container == target)
    return true;
  if(auto list = value.target<std::vector<ossia::value>>())
    return std::ranges::any_of(*list, [target](const auto& child) {
      return contains_container(child, target);
    });
  if(auto map = value.target<ossia::value_map_type>())
    return std::ranges::any_of(*map, [target](const auto& entry) {
      return contains_container(entry.second, target);
    });
  return false;
}
}

inline bool from_ossia_value(const ossia::value& src, std::vector<ossia::value>& dst)
{
  if(auto list = src.target<std::vector<ossia::value>>(); list)
  {
    if(list == &dst)
      return true;
    if(detail::contains_value(dst, &src) || detail::contains_container(src, &dst))
    {
      auto snapshot = *list;
      dst = std::move(snapshot);
    }
    else
      dst = *list;
  }
  else
    dst = ossia::convert<std::vector<ossia::value>>(src);
  return true;
}
inline bool from_ossia_value(const ossia::value& src, ossia::value_map_type& dst)
{
  if(auto map = src.target<ossia::value_map_type>(); map)
  {
    if(map == &dst)
      return true;
    if(detail::contains_value(dst, &src) || detail::contains_container(src, &dst))
    {
      auto snapshot = *map;
      dst = std::move(snapshot);
    }
    else
      dst = *map;
  }
  else
    dst = ossia::convert<ossia::value_map_type>(src);
  return true;
}
template <avnd::optional_ish T>
void from_ossia_value(const ossia::value& src, T& dst)
{
  using value_type = typename T::value_type;
  if constexpr(std::is_empty_v<value_type>)
  {
    dst = T{std::in_place};
  }
  else
  {
    value_type val;
    if(from_ossia_value(src, val))
      dst.emplace(std::move(val));
  }
}

template <avnd::type_wrapper T>
bool from_ossia_value(const ossia::value& src, T& dst)
{
  auto& [obj] = dst;
  from_ossia_value(src, obj);
  return true;
}

inline bool from_ossia_value(const ossia::value& src, bool& dst)
{
  // Numbers too, as ossia::convert<bool> does (non-zero is true): a toggle
  // driven by a cable or an OSC controller mostly gets 0 / 1 rather than a
  // bool. An impulse or a string is still no boolean.
  switch(src.get_type())
  {
    case ossia::val_type::BOOL:
      dst = *src.target<bool>();
      return true;
    case ossia::val_type::INT:
      dst = *src.target<int>() != 0;
      return true;
    case ossia::val_type::FLOAT:
      dst = *src.target<float>() != 0.f;
      return true;
    default:
      return false;
  }
}

inline void from_ossia_value(auto& field, const ossia::value& src, ossia::value& dst)
{
  dst = src;
}

inline void
from_ossia_value(auto& field, const ossia::value& src, std::optional<ossia::value>& dst)
{
  dst = src;
}

// Forward-declared so the generic 3-arg dispatcher below resolves them
// at template-definition time.
template <typename T>
  requires avnd::view_tensor_like<T>
inline bool from_ossia_value(const ossia::value& src, T& dst);
template <typename T>
  requires(avnd::tensor_like<T> && !avnd::view_tensor_like<T>)
inline bool from_ossia_value(const ossia::value& src, T& dst);

OSSIA_INLINE void from_ossia_value(auto& field, const ossia::value& src, auto& dst)
{
  from_ossia_value(src, dst);
}

template <avnd::multi_value_parameter Field, typename Val>
inline void from_ossia_value(Field& field, const ossia::value& src, Val& dst)
{
  using elt = std::decay_t<decltype(field.value)>;
  auto& list = field.list;
  list.clear();
  auto push = [&](const ossia::value& v) {
    if(list.size() >= list.capacity())
      return;
    switch(v.get_type())
    {
      case ossia::val_type::FLOAT:
      case ossia::val_type::INT:
      case ossia::val_type::BOOL:
        list.push_back(ossia::convert<elt>(v));
        break;
      default:
        break;
    }
  };
  auto push_vec = [&](const auto& vec) {
    for(float f : vec)
      if(list.size() < list.capacity())
        list.push_back(static_cast<elt>(f));
  };

  switch(src.get_type())
  {
    case ossia::val_type::LIST:
      for(const auto& v : *src.target<std::vector<ossia::value>>())
        push(v);
      break;
    case ossia::val_type::VEC2F:
      push_vec(*src.target<ossia::vec2f>());
      break;
    case ossia::val_type::VEC3F:
      push_vec(*src.target<ossia::vec3f>());
      break;
    case ossia::val_type::VEC4F:
      push_vec(*src.target<ossia::vec4f>());
      break;
    default:
      from_ossia_value(src, dst);
      if(list.capacity() > 0)
        list.push_back(dst);
      return;
  }
  if(!list.empty())
    dst = list.front();
}

// A name-only range uses positions on the wire. A numeric pair range
// instead carries its stored values (which may be sparse or reordered).
// Return views into the static table, never into a transient cable message.
template <avnd::enum_ish_parameter Field>
struct choice_table
{
  using value_type = std::decay_t<decltype(Field::value)>;
  static constexpr auto range = [] {
    if constexpr(requires { avnd::get_range<Field>().values[0]; })
      return avnd::get_range<Field>();
    else
    {
      struct reflected
      {
        decltype(avnd::enum_names<value_type>()) values;
      };
      return reflected{avnd::enum_names<value_type>()};
    }
  }();
  static constexpr int count = int(std::size(range.values));
  static constexpr bool paired = requires { range.values[0].second; };
  static constexpr bool named = requires { std::string_view{range.values[0]}; };
  static constexpr bool text = std::is_convertible_v<value_type, std::string_view>;

  static constexpr decltype(auto) element(int i) noexcept
  {
    if constexpr(paired)
      return (range.values[i].second);
    else if constexpr(!named || text)
      return (range.values[i]);
    else if constexpr(!avnd::has_range<Field>)
      return value_type(avnd::enum_values<value_type>()[i]);
    else
      return static_cast<value_type>(i);
  }

  static int index(const ossia::value& src) noexcept
  {
    const auto* str = src.target<std::string>();
    if(str)
    {
      // As in Process::ComboBox, an actual stored string wins over a
      // different entry's label. Labels in turn win over digit parsing.
      if constexpr(paired && text)
        for(int i = 0; i < count; ++i)
          if(*str == std::string_view{element(i)})
            return i;
      for(int i = 0; i < count; ++i)
      {
        if constexpr(paired)
        {
          if(*str == std::string_view{range.values[i].first})
            return i;
        }
        else if constexpr(named)
        {
          if(*str == std::string_view{range.values[i]})
            return i;
        }
      }
    }

    double number{};
    if(str)
    {
      if constexpr(std::is_floating_point_v<value_type> && !named)
      {
        const auto n = ossia::parse_strict<float>(*str);
        if(!n)
          return -1;
        number = *n;
      }
      else
      {
        const auto n = ossia::parse_strict<int64_t>(*str);
        if(!n)
          return -1;
        number = *n;
      }
    }
    else if(auto* f = src.target<float>())
      number = *f;
    else if(auto* n = src.target<int>())
      number = *n;
    else if(auto* b = src.target<bool>())
      number = *b;
    else
      return -1;
    if(!ossia::safe_isfinite(number) || count == 0)
      return -1;

    if constexpr(!text && !named)
    {
      // ossia carries a floating element as a float, including a double
      // narrowed by a host. Compare in that same wire representation.
      using wire = std::conditional_t<std::is_floating_point_v<value_type>, float, double>;
      for(int i = 0; i < count; ++i)
        if(number == static_cast<wire>(element(i)))
          return i;
      if constexpr(!avnd::enum_parameter<Field>)
        return -1;
    }
    // The execution binding truncates fractional enum positions and clamps
    // both ends. Bound before converting: a large float need not fit in int.
    return int(std::clamp(number, 0., double(count - 1)));
  }
};

template <avnd::enum_ish_parameter Field, typename Val>
inline bool from_ossia_value(Field&, const ossia::value& src, Val& dst)
{
  if constexpr(avnd::folder_items_parameter<Field> || avnd::dynamic_items_parameter<Field>)
  {
    // The static '-' is not the runtime item list. A folder takes names or
    // numeric strings; a dynamic index must not be clamped to that one item.
    if(!src.target<std::string>() && !src.target<float>() && !src.target<int>())
      return false;
    if constexpr(std::is_integral_v<Val>)
    {
      if(auto* str = src.target<std::string>())
      {
        const auto i = ossia::parse_strict<int>(*str);
        if(!i)
          return false;
        dst = *i;
        return true;
      }
      if(auto* f = src.target<float>();
         f && (!ossia::safe_isfinite(*f) || double(*f) > std::numeric_limits<int>::max()
               || double(*f) < std::numeric_limits<int>::min()))
        return false;
    }
    from_ossia_value(src, dst);
    return true;
  }
  else
  {
    using table = choice_table<Field>;
    const int i = table::index(src);
    if(i < 0)
      return false;
    dst = table::element(i);
    return true;
  }
}

template <avnd::curve_port Field, typename Val>
inline void from_ossia_value(Field& field, const ossia::value& src, Val& dst)
{
#if AVND_OSSIA_HAS_CURVE
  auto segments = src.template target<std::vector<ossia::value>>();
  if(!segments)
    return;
  convert_to_curve{}(dst, *segments);
#endif
}

namespace tensor_detail
{
inline void infer_tensor_shape(
    const ossia::value& v, std::vector<std::size_t>& shape, std::size_t depth) noexcept
{
  auto* list = v.target<std::vector<ossia::value>>();
  if(!list)
    return;
  if(shape.size() <= depth)
    shape.resize(depth + 1, 0);
  if(list->size() > shape[depth])
    shape[depth] = list->size();
  if(!list->empty())
    infer_tensor_shape((*list)[0], shape, depth + 1);
}

template <typename T>
inline void fill_tensor_data(
    const ossia::value& v, T* data, const std::vector<std::size_t>& shape,
    std::size_t depth, std::size_t& out_idx) noexcept
{
  if(depth >= shape.size())
    return;
  auto* list = v.target<std::vector<ossia::value>>();
  const std::size_t depth_size = shape[depth];
  if(depth + 1 == shape.size())
  {
    if(list)
    {
      for(std::size_t i = 0; i < depth_size; ++i)
        data[out_idx++]
            = i < list->size() ? static_cast<T>(ossia::convert<float>((*list)[i])) : T{};
    }
    else
    {
      data[out_idx++] = static_cast<T>(ossia::convert<float>(v));
      for(std::size_t i = 1; i < depth_size; ++i)
        data[out_idx++] = T{};
    }
    return;
  }
  std::size_t inner = 1;
  for(std::size_t d = depth + 1; d < shape.size(); ++d)
    inner *= shape[d];
  for(std::size_t i = 0; i < depth_size; ++i)
  {
    if(list && i < list->size())
      fill_tensor_data((*list)[i], data, shape, depth + 1, out_idx);
    else
      for(std::size_t k = 0; k < inner; ++k)
        data[out_idx++] = T{};
  }
}
} // namespace tensor_detail

template <typename T>
  requires avnd::view_tensor_like<T>
inline bool from_ossia_value(const ossia::value& src, T& dst)
{
  using elem_t = avnd::tensor_element<T>;
  std::vector<std::size_t> shape;
  tensor_detail::infer_tensor_shape(src, shape, 0);
  std::size_t total = 1;
  for(auto d : shape)
    total *= d;
  if(total == 0)
  {
    avnd::set_view_buffer(dst, static_cast<elem_t*>(nullptr), {}, {});
    return false;
  }
  auto buf = std::make_shared<std::vector<elem_t>>(total);
  std::size_t idx = 0;
  tensor_detail::fill_tensor_data(src, buf->data(), shape, 0, idx);
  avnd::set_view_buffer(
      dst, buf->data(), std::move(shape), std::shared_ptr<void>(buf, buf->data()));
  return true;
}

template <typename T>
  requires(avnd::tensor_like<T> && !avnd::view_tensor_like<T>)
inline bool from_ossia_value(const ossia::value& src, T& dst)
{
  using elem_t = avnd::tensor_element<T>;
  std::vector<std::size_t> shape;
  tensor_detail::infer_tensor_shape(src, shape, 0);
  if constexpr(avnd::resizable_tensor_like<T>)
    avnd::resize_to(dst, shape);
  elem_t* data = avnd::data_of(dst);
  if(!data)
    return false;
  std::size_t idx = 0;
  tensor_detail::fill_tensor_data(src, data, shape, 0, idx);
  return true;
}

template <typename arg_t>
static constexpr ossia::val_type type_for_arg()
{
  if constexpr(std::floating_point<arg_t>)
  {
    return ossia::val_type::FLOAT;
  }
  else if constexpr(std::integral<arg_t>)
  {
    return ossia::val_type::INT;
  }
  else if constexpr(std::is_same_v<arg_t, bool>)
  {
    return ossia::val_type::BOOL;
  }
  else if constexpr(std::is_same_v<arg_t, const char*>)
  {
    return ossia::val_type::STRING;
  }
  else if constexpr(std::is_same_v<arg_t, std::string_view>)
  {
    return ossia::val_type::STRING;
  }
  else if constexpr(std::is_same_v<arg_t, std::string>)
  {
    return ossia::val_type::STRING;
  }
  else if constexpr(std::is_same_v<arg_t, std::array<float, 2>>)
  {
    return ossia::val_type::VEC2F;
  }
  else if constexpr(std::is_same_v<arg_t, std::array<float, 3>>)
  {
    return ossia::val_type::VEC3F;
  }
  else if constexpr(std::is_same_v<arg_t, std::array<float, 4>>)
  {
    return ossia::val_type::VEC4F;
  }
  else if constexpr(avnd::vector_ish<arg_t> || avnd::set_ish<arg_t>)
  {
    return ossia::val_type::LIST;
  }
  else if constexpr(avnd::map_ish<arg_t>)
  {
    return ossia::val_type::LIST;
  }
  else if constexpr(avnd::variant_ish<arg_t>)
  {
    return ossia::val_type::LIST;
  }
  else if constexpr(avnd::optional_ish<arg_t>)
  {
    return ossia::val_type::LIST;
  }
  else if constexpr(std::is_aggregate_v<arg_t>)
  {
    if constexpr(avnd::has_field_names<arg_t>)
      return ossia::val_type::MAP;
    else
      return ossia::val_type::LIST;
  }
  return ossia::val_type::IMPULSE;
}
}
