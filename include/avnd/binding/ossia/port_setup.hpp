#pragma once
#include <avnd/binding/ossia/port_base.hpp>
#include <avnd/common/struct_reflection.hpp>
#include <avnd/concepts/soundfile.hpp>
#include <avnd/wrappers/controls.hpp>
#include <avnd/wrappers/metadatas.hpp>
#include <avnd/wrappers/widgets.hpp>
#include <ossia/dataflow/graph_node.hpp>
#include <ossia/dataflow/port.hpp>
#include <ossia/network/common/extended_types.hpp>
#include <ossia/network/dataspace/dataspace_visitors.hpp>
#include <tuplet/tuple.hpp>

#include <algorithm>
#include <iterator>
#include <type_traits>
#include <utility>
#include <vector>

namespace oscr
{
// Compile-time map of avnd concept to ossia port

template <typename N, typename T>
struct get_ossia_inlet_type;
template <typename N, avnd::audio_port T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::audio_inlet;
};

template <typename N, avnd::parameter_port T>
  requires(!ossia_port<T>)
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::value_inlet;
};
template <typename N, avnd::parameter_port T>
  requires(ossia_value_port<T>)
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::value_inlet;
};
template <typename N, avnd::parameter_port T>
  requires(ossia_audio_port<T>)
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::audio_inlet;
};
template <typename N, avnd::parameter_port T>
  requires(ossia_midi_port<T>)
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::midi_inlet;
};

template <typename N, avnd::dynamic_ports_port T>
struct get_ossia_inlet_type<N, T>
{
  using base_type = typename decltype(T{}.ports)::value_type;
  using type = std::vector<typename get_ossia_inlet_type<N, base_type>::type*>;
};
template <typename N, avnd::midi_port T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::midi_inlet;
};
template <typename N, avnd::buffer_port T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::texture_inlet;
};
template <typename N, avnd::texture_port T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::texture_inlet;
};
template <typename N, avnd::soundfile_port T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::value_inlet;
};
template <typename N, avnd::midifile_port T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::value_inlet;
};
template <typename N, avnd::raw_file_port T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::value_inlet;
};
template <typename N, avnd::message T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::value_inlet;
};
template <typename N, avnd::unreflectable_message<N> T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::value_inlet;
};
template <typename N, avnd::geometry_port T>
struct get_ossia_inlet_type<N, T>
{
  using type = ossia::geometry_inlet;
};

template <typename N, typename T>
struct get_ossia_outlet_type;
template <typename N, avnd::audio_port T>
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::audio_outlet;
};
template <typename N, avnd::parameter_port T>
  requires(!ossia_port<T>)
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::value_outlet;
};
template <typename N, avnd::parameter_port T>
  requires(ossia_value_port<T>)
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::value_outlet;
};
template <typename N, avnd::parameter_port T>
  requires(ossia_audio_port<T>)
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::audio_outlet;
};
template <typename N, avnd::parameter_port T>
  requires(ossia_midi_port<T>)
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::midi_outlet;
};

template <typename N, avnd::dynamic_ports_port T>
struct get_ossia_outlet_type<N, T>
{
  using base_type = typename decltype(T{}.ports)::value_type;
  using type = std::vector<typename get_ossia_outlet_type<N, base_type>::type*>;
};
template <typename N, avnd::midi_port T>
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::midi_outlet;
};
template <typename N, avnd::buffer_port T>
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::texture_outlet;
};
template <typename N, avnd::texture_port T>
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::texture_outlet;
};
template <typename N, avnd::attachment_port T>
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::texture_outlet;
};
template <typename N, avnd::gpu_render_target_output_port T>
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::texture_outlet;
};
template <typename N, avnd::callback T>
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::value_outlet;
};
template <typename N, avnd::geometry_port T>
struct get_ossia_outlet_type<N, T>
{
  using type = ossia::geometry_outlet;
};

template <typename Tuple, typename F, std::size_t... I>
void for_each_port_slot_impl(Tuple& t, F&& f, std::index_sequence<I...>)
{
  (f(tuplet::get<I>(t)), ...);
}
template <typename Tuple, typename F>
void for_each_port_slot(Tuple& t, F&& f)
{
  for_each_port_slot_impl(
      t, f, std::make_index_sequence<std::tuple_size_v<std::remove_cvref_t<Tuple>>>{});
}

//! Frees the ports held in every vector slot of a port tuple: the dynamic
//! ports are heap-allocated, the others are members of the tuple itself.
template <typename Tuple>
void delete_dynamic_ports(Tuple& t) noexcept
{
  for_each_port_slot(t, [](auto& slot) {
    if constexpr(requires { slot.begin(); slot.clear(); })
    {
      for(auto p : slot)
        delete p;
      slot.clear();
    }
  });
}

template <typename T>
struct inlet_storage
{
  // Type of the "inputs" struct:
  // struct inputs {
  //   struct a: audio_in { } a;
  //   struct b: audio_out { } b;
  //   struct c: control_inlet { float value; } c;
  // };
  using inputs_type = typename avnd::inputs_type<T>::type;

  // typelist<a, b, c>
  using inputs_tuple = typename avnd::inputs_type<T>::tuple;

  // inputs_getter<a> -> ossia::value_port
  template <typename Port>
  using inputs_getter = typename get_ossia_inlet_type<T, Port>::type;

  // tuple<ossia::audio_inlet, ossia::audio_outlet, ossia::value_inlet>
  using ossia_inputs_tuple = boost::mp11::mp_rename<
      boost::mp11::mp_transform<inputs_getter, inputs_tuple>, tuplet::tuple>;
  ossia_inputs_tuple ports;

  inlet_storage() = default;
  inlet_storage(const inlet_storage&) = delete;
  inlet_storage& operator=(const inlet_storage&) = delete;
  ~inlet_storage() { delete_dynamic_ports(ports); }
};

template <typename T>
struct outlet_storage
{
  using outputs_type = typename avnd::outputs_type<T>::type;
  using outputs_tuple = typename avnd::outputs_type<T>::tuple;

  template <typename Port>
  using outputs_getter = typename get_ossia_outlet_type<T, Port>::type;

  using ossia_outputs_tuple = boost::mp11::mp_rename<
      boost::mp11::mp_transform<outputs_getter, outputs_tuple>, tuplet::tuple>;
  ossia_outputs_tuple ports;

  outlet_storage() = default;
  outlet_storage(const outlet_storage&) = delete;
  outlet_storage& operator=(const outlet_storage&) = delete;
  ~outlet_storage() { delete_dynamic_ports(ports); }
};

struct setup_value_port
{

  static constexpr double min_domain_value = std::numeric_limits<int>::lowest() / 256.;
  static constexpr double max_domain_value = std::numeric_limits<int>::max() / 256.;

  template <avnd::parameter_with_minmax_range_ignore_init T>
  static ossia::domain range_to_domain()
  {
    static constexpr auto dom = avnd::get_range<T>();
    if constexpr(std::is_floating_point_v<decltype(dom.min)>)
      if constexpr(dom.min > min_domain_value && dom.max < max_domain_value)
        return ossia::make_domain((float)dom.min, (float)dom.max);

    if constexpr(avnd::parameter_with_minmax_range<T>)
    {
      if constexpr(std::is_same_v<std::decay_t<decltype(dom.init)>, bool>)
        return ossia::domain_base<bool>{};
      else if constexpr(dom.min > min_domain_value && dom.max < max_domain_value)
        return ossia::make_domain(dom.min, dom.max);
    }
    else if constexpr(dom.min > min_domain_value && dom.max < max_domain_value)
      return ossia::make_domain(dom.min, dom.max);

    return ossia::domain{};
  }

  template <avnd::string_parameter T>
  static ossia::domain range_to_domain()
  {
    // FIXME
    return {};
  }

  template <avnd::enum_parameter T>
  static ossia::domain range_to_domain()
  {
    ossia::domain_base<std::string> d;
#if !defined(_MSC_VER)
    static constexpr auto dom = avnd::get_enum_choices<T>();
    d.values.assign(std::begin(dom), std::end(dom));
#endif
    return d;
  }

  template <typename T>
  static ossia::domain range_to_domain()
  {
    if constexpr(avnd::has_range<T> && requires { avnd::get_range<T>().values; })
    {
      static constexpr auto dom = avnd::get_range<T>();
      if constexpr(requires { std::string_view{dom.values[0].first}; })
      {
        // Case for combo_pair things
        using val_type = std::decay_t<decltype(T::value)>;
        ossia::domain_base<val_type> v;
        for(auto& val : dom.values)
        {
          v.values.push_back(val.second);
        }
        return v;
      }
      else
      {
        // Just strings
        ossia::domain_base<std::string> d;
        d.values.assign(std::begin(dom.values), std::end(dom.values));
        return d;
      }
    }
    else
    {
      return {};
    }
  }

  template <typename Field>
  static constexpr void setup_port_is_event(ossia::value_port& port) noexcept
  {
    if constexpr(requires { bool(Field::event); })
      port.is_event = Field::event;
    else
      port.is_event = true;
  }

  template <typename Field>
    requires avnd::optional_ish<decltype(Field::value)>
  static void setup(ossia::value_port& port)
  {
    using concrete_val_type
        = std::remove_cvref_t<decltype(*std::declval<Field>().value)>;
    struct fake_parameter : Field
    {
      concrete_val_type value;
    };
    setup<fake_parameter>(port);
    // The value is only there when something arrived: an event port, whatever
    // the concrete type's own setup did (an ossia::value one sets nothing).
    setup_port_is_event<Field>(port);
  }

  template <avnd::int_parameter Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::val_type::INT;
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  template <avnd::float_parameter Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::val_type::FLOAT;
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  template <avnd::bool_parameter Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::val_type::BOOL;
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  template <avnd::string_parameter Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::val_type::STRING;
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  template <avnd::soundfile_port Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::val_type::STRING;
    port.domain = ossia::domain{};
  }

  // Strings, like the domain: a port of another type would turn the names
  // into numbers before they are resolved. Indices still resolve as digits.
  template <avnd::enum_parameter Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::val_type::STRING;
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  // These concepts nest: an xyzw value also satisfies xyz and xy.
  template <avnd::xy_parameter Field>
    requires(!avnd::xyz_parameter<Field>)
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::cartesian_2d_u{};
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  template <avnd::xyz_parameter Field>
    requires(!avnd::xyzw_parameter<Field>)
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    // No unit: a rotation and a scale have three components too, and neither
    // is a position. A port that is one says so with halp_meta(unit, ...).
    port.type = ossia::val_type::VEC3F;
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  template <avnd::xyzw_parameter Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    // No unit: orientation.axis is the only xyzw one and means something else.
    port.type = ossia::val_type::VEC4F;
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  //! {value, unit}: see halp::grid_value
  template <avnd::grid_parameter Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::val_type::VEC2F;
    port.domain = {};
  }

  template <avnd::rgb_parameter Field>
    requires(!avnd::rgba_parameter<Field>)
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::rgb_u{};
    port.domain = {};
  }

  template <avnd::rgba_parameter Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::rgba_u{};
    port.domain = {};
  }

  template <avnd::span_parameter_port Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::list_type();
    port.domain = setup_value_port::range_to_domain<Field>();
  }

  template <avnd::tensor_port Field>
  static void setup(ossia::value_port& port)
  {
    setup_port_is_event<Field>(port);
    port.type = ossia::list_type();
  }

  template <typename Field>
  static void setup(ossia::value_port& port)
  {
    if constexpr(ossia_value_port<Field>)
      port.is_event = Field::is_event();
    else if constexpr(requires { bool(Field::event); })
      port.is_event = Field::event;
    if constexpr(requires { Field::value; })
    {
      if constexpr(avnd::optional_ish<decltype(Field::value)>)
        port.is_event = true;
    }
  }

  //! halp_meta(unit, "..."), which takes precedence over the shape of the value.
  template <typename Field>
  static void setup_declared_unit(ossia::value_port& port)
  {
    if constexpr(avnd::has_unit<Field>)
    {
      static constexpr auto unit = avnd::get_unit<Field>();
      if(!unit.empty())
      {
        // Not parse_dataspace: that one only knows the eight dataspace names.
        if(auto u = ossia::parse_pretty_unit(unit))
          port.type = u;
      }
    }
  }

  template <typename Field>
  static void setup_port(ossia::value_port& port)
  {
    using Port = avnd::concrete_port_type<Field>;
    setup_value_port{}.setup<Port>(port);
    setup_declared_unit<Port>(port);
  }
};

template <typename Exec_T>
struct setup_inlets
{
  Exec_T& self;
  ossia::inlets& inlets;

  template <std::size_t Idx, typename Field>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl, ossia::value_inlet& port) const noexcept
  {
    inlets.push_back(std::addressof(port));

    setup_value_port::setup_port<Field>(*port);
    // A typed source would otherwise stringify an entire list, narrow a
    // grid to two components or reduce a vector to its first scalar before
    // we can select the voice. Retain declared units and range mapping.
    using processor = typename Exec_T::processor_type;
    if constexpr(voice_scalar<processor, Field> || voice_event<processor, Field>
                 || avnd::time_control_port<Field>
                 || avnd::grid_parameter<Field> || avnd::enum_ish_parameter<Field>)
      if(port->type.template target<ossia::val_type>())
        port->type = ossia::complex_type{};
  }

  template <std::size_t Idx, typename Field, typename OssiaPortType>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl,
      std::vector<OssiaPortType*>& port) const noexcept
  {
    const int expected
        = std::max(0, self.dynamic_ports.num_in_ports(avnd::field_index<Idx>{}));
    while(std::ssize(port) < expected)
      port.push_back(new OssiaPortType); // Freed by inlet_storage / delete_dynamic_ports
    while(std::ssize(port) > expected)
    {
      delete port.back();
      port.pop_back();
    }

    for(auto& p : port)
      (*this)(ctrl, *p);
  }

  template <std::size_t Idx, typename Field>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl, ossia::audio_inlet& port) const noexcept
  {
    inlets.push_back(std::addressof(port));
  }

  template <std::size_t Idx, typename Field>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl, ossia::midi_inlet& port) const noexcept
  {
    inlets.push_back(std::addressof(port));
  }

  template <std::size_t Idx, typename Field>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl, ossia::texture_inlet& port) const noexcept
  {
    inlets.push_back(std::addressof(port));
  }
  template <std::size_t Idx, avnd::geometry_port Field>
  void operator()(avnd::field_reflection<Idx, Field> ctrl, ossia::geometry_inlet& port)
      const noexcept
  {
    inlets.push_back(std::addressof(port));
  }
};

template <typename Exec_T>
struct setup_outlets
{
  Exec_T& self;
  ossia::outlets& outlets;
  template <std::size_t Idx, typename Field>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl, ossia::value_outlet& port) const noexcept
  {
    outlets.push_back(std::addressof(port));

    setup_value_port::setup_port<Field>(*port);
  }

  template <std::size_t Idx, typename Field, typename OssiaPortType>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl,
      std::vector<OssiaPortType*>& port) const noexcept
  {
    const int expected
        = std::max(0, self.dynamic_ports.num_out_ports(avnd::field_index<Idx>{}));
    while(std::ssize(port) < expected)
      port.push_back(new OssiaPortType); // Freed by outlet_storage / delete_dynamic_ports
    while(std::ssize(port) > expected)
    {
      delete port.back();
      port.pop_back();
    }

    for(auto& p : port)
      (*this)(ctrl, *p);
  }

  template <std::size_t Idx, avnd::callback Field>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl, ossia::value_outlet& port) const noexcept
  {
    // FIXME likely there are interesting things to do
    outlets.push_back(std::addressof(port));
  }

  template <std::size_t Idx, typename Field>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl, ossia::audio_outlet& port) const noexcept
  {
    outlets.push_back(std::addressof(port));
  }

  template <std::size_t Idx, typename Field>
  void operator()(
      avnd::field_reflection<Idx, Field> ctrl, ossia::midi_outlet& port) const noexcept
  {
    outlets.push_back(std::addressof(port));
  }

  template <std::size_t Idx, typename Field>
  void operator()(avnd::field_reflection<Idx, Field> ctrl, ossia::texture_outlet& port)
      const noexcept
  {
    outlets.push_back(std::addressof(port));
  }

  template <std::size_t Idx, avnd::geometry_port Field>
  void operator()(avnd::field_reflection<Idx, Field> ctrl, ossia::geometry_outlet& port)
      const noexcept
  {
    outlets.push_back(std::addressof(port));
  }
};

template <typename Exec_T, typename Obj_T>
struct setup_variable_audio_ports
{
  Exec_T& self;
  Obj_T& impl;

  using in_refl = avnd::audio_bus_input_introspection<Obj_T>;
  using out_refl = avnd::audio_bus_output_introspection<Obj_T>;

  template <avnd::variable_poly_audio_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::audio_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    ctrl.request_channels = [&ctrl, &s = self](int x) {
      ctrl.channels = x;
      s.channels.set_input_channels(s.impl, in_refl::template unmap<Idx>(), x);
      s.audio_channels_changed = true;
    };
  }

  template <avnd::variable_poly_audio_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::audio_outlet& port, avnd::field_index<Idx>) const noexcept
  {
    ctrl.request_channels = [&ctrl, &s = self](int x) {
      ctrl.channels = x;
      s.channels.set_output_channels(s.impl, out_refl::template unmap<Idx>(), x);
      s.audio_channels_changed = true;
    };
  }

  void operator()(auto&&...) const noexcept { }
};

template <typename Exec_T, typename Obj_T>
struct setup_raw_ossia_ports
{
  Exec_T& self;
  Obj_T& impl;

  template <ossia_port Field, std::size_t Idx>
  void operator()(Field& ctrl, auto& port, avnd::field_index<Idx>) const noexcept
  {
    ctrl.value = &port.data;

    if constexpr(Field::is_event())
    {
      if_possible(ctrl.value->is_event = true);
    }
  }

  void operator()(auto&&...) const noexcept { }
};
}
