#include <avnd/wrappers/bypass.hpp>
#include <halp/audio.hpp>
#include <halp/bypass.hpp>
#include <halp/controls.hpp>
#include <halp/meta.hpp>

namespace
{
// Plain C++
struct plain_port
{
  static consteval auto name() { return "x"; }
  float value;
};

struct plain
{
  struct bypass
  {
    static constexpr int input = 1;
    static constexpr int output = 0;
  };
  struct
  {
    plain_port gain, signal;
  } inputs;
  struct
  {
    plain_port signal;
  } outputs;
  void operator()() { }
};

struct plain_none
{
  enum
  {
    no_bypass
  };
  struct
  {
    plain_port a;
  } inputs;
  struct
  {
    plain_port a;
  } outputs;
  void operator()() { }
};

struct plain_silent_about_it
{
  struct
  {
    plain_port a;
  } inputs;
  struct
  {
    plain_port a;
  } outputs;
  void operator()() { }
};

// With the helpers
struct helped
{
  halp_meta(name, "Helped")
  halp_bypass(2, 1);
  struct
  {
    halp::knob_f32<"Gain"> gain;
    halp::dynamic_audio_bus<"Side", double> side;
    halp::dynamic_audio_bus<"In", double> audio;
  } inputs;
  struct
  {
    halp::val_port<"Level", float> level;
    halp::dynamic_audio_bus<"Out", double> audio;
  } outputs;
  void operator()(int) { }
};

struct helped_none
{
  halp_meta(name, "Helped none")
  halp_flag(no_bypass);
  struct
  {
    halp::dynamic_audio_bus<"In", double> audio;
  } inputs;
  struct
  {
    halp::dynamic_audio_bus<"Out", double> audio;
  } outputs;
  void operator()(int) { }
};
}

static_assert(avnd::get_bypass<plain>().kind == avnd::bypass_kind::ports);
static_assert(avnd::get_bypass<plain>().input == 1);
static_assert(avnd::get_bypass<plain>().output == 0);
static_assert(avnd::get_bypass<plain_none>().kind == avnd::bypass_kind::none);
static_assert(
    avnd::get_bypass<plain_silent_about_it>().kind == avnd::bypass_kind::unspecified);
static_assert(avnd::get_bypass<helped>().kind == avnd::bypass_kind::ports);
static_assert(avnd::get_bypass<helped>().input == 2);
static_assert(avnd::get_bypass<helped>().output == 1);
static_assert(avnd::get_bypass<helped_none>().kind == avnd::bypass_kind::none);
