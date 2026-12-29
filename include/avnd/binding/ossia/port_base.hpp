#pragma once

#include <avnd/common/concepts_polyfill.hpp>
#include <avnd/wrappers/effect_container.hpp>
#include <ossia/dataflow/port.hpp>

namespace oscr
{
// A type-only input aggregate is shared; only instance-owned controls can
// receive different values. In particular a time chooser stores a float but
// its incoming [duration, sync, ...] is a single structured value.
template <typename T>
concept independent_voice_inputs = avnd::inputs_is_value<T> && requires {
  avnd::effect_container<T>::multi_instance;
};

template <typename T, typename Field>
concept voice_scalar = independent_voice_inputs<T> && !avnd::time_control_port<Field>
                       && !avnd::smooth_parameter_port<Field>
                       && !avnd::multi_value_parameter<Field>
                       && (std::is_arithmetic_v<decltype(Field::value)>
                           || avnd::enum_ish_parameter<Field>);

// A bang is an optional empty event. Do not split optional aggregates
// (such as an optional XY pair) into scalar components.
template <typename T, typename Field>
concept voice_event = independent_voice_inputs<T> && !avnd::multi_value_parameter<Field>
                      && avnd::optional_ish<decltype(Field::value)>
                      && (std::is_empty_v<typename decltype(Field::value)::value_type>
                          || std::is_arithmetic_v<typename decltype(Field::value)::value_type>);

template <typename T, typename Field>
concept voice_chooser = independent_voice_inputs<T>
                        && (avnd::time_control_port<Field> || avnd::grid_parameter<Field>);

template <typename Port>
concept ossia_value_port = requires(Port p) {
  { p.value } -> std::convertible_to<ossia::value_port*>;
};
template <typename Port>
concept ossia_audio_port = requires(Port p) {
  { p.value } -> std::convertible_to<ossia::audio_port*>;
};
template <typename Port>
concept ossia_midi_port = requires(Port p) {
  { p.value } -> std::convertible_to<ossia::midi_port*>;
};
template <typename Port>
concept ossia_port
    = ossia_value_port<Port> || ossia_audio_port<Port> || ossia_midi_port<Port>;
}
