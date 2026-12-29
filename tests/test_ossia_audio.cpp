#include "../examples/Advanced/Audio/BeatJuggler.hpp"
#include "../examples/Advanced/Audio/Gater.hpp"
#include "../examples/Advanced/Audio/HalfTime.hpp"
#include "../examples/Advanced/Audio/TimeShaper.hpp"
#include "../examples/Advanced/Audio/Modulator.hpp"
#include "../examples/Advanced/Audio/Retrigger.hpp"
#include "../examples/Advanced/Audio/Scratch.hpp"
#include "../examples/Advanced/Audio/Scatter.hpp"
#include "../examples/Advanced/Audio/Shuffler.hpp"

#include "../examples/Advanced/Utilities/VoiceDistribute.hpp"
#include "../examples/Advanced/Utilities/VoiceSpread.hpp"

#include <ossia/dataflow/execution_state.hpp>
#include <ossia/dataflow/graph/graph_utils.hpp>
#include <ossia/dataflow/graph_edge.hpp>

#include <avnd/binding/ossia/data_node.hpp>
#include <avnd/binding/ossia/mono_audio_node.hpp>
#include <avnd/binding/ossia/ossia_audio_node.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <halp/audio.hpp>
#include <halp/controls.hpp>
#include <halp/dynamic_combobox.hpp>
#include <halp/folder_combobox.hpp>
#include <halp/grid_chooser.hpp>
#include <halp/meta.hpp>

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

// The nodes are driven the way libossia's graph drives them: each tick
// init_node() copies the upstream outlets into the inlets, run() processes,
// teardown_node() empties the inlets again. An inlet thus has no channel at
// all on every tick without a live source.
namespace
{
//! Set while the node runs, i.e. on the audio thread.
bool ticking = false;

struct BusAccumulator
{
  struct ins
  {
    halp::dynamic_audio_bus<"Input", double> audio;
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
  } outputs;

  std::vector<double> sums;
  int prepared_channels = -1;
  int prepares_while_ticking = 0;
  void prepare(halp::setup setup)
  {
    prepared_channels = setup.input_channels;
    prepares_while_ticking += ticking;
    sums.assign(setup.input_channels, 3.);
  }
  void operator()(int frames)
  {
    for(int c = 0; c < outputs.audio.channels; ++c)
      for(int i = 0; i < frames; ++i)
        outputs.audio.samples[c][i]
            = c < int(sums.size()) ? sums[c] += inputs.audio.samples[c][i] : 0.;
  }
};

struct TwoBuses
{
  struct ins
  {
    halp::dynamic_audio_bus<"A", double> a;
    halp::dynamic_audio_bus<"B", double> b;
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Out A", &ins::a> a;
    halp::mimic_audio_bus<"Out B", &ins::b> b;
  } outputs;

  int prepared_a = -1, prepared_b = -1;
  int prepares_while_ticking = 0;
  void prepare(halp::setup)
  {
    prepared_a = inputs.a.channels;
    prepared_b = inputs.b.channels;
    prepares_while_ticking += ticking;
  }
  void operator()(int frames)
  {
    for(int c = 0; c < outputs.a.channels; ++c)
      for(int i = 0; i < frames; ++i)
        outputs.a.samples[c][i] = inputs.a.samples[c][i];
    for(int c = 0; c < outputs.b.channels; ++c)
      for(int i = 0; i < frames; ++i)
        outputs.b.samples[c][i] = inputs.b.samples[c][i];
  }
};

struct MonoGain
{
  struct
  {
    halp::hslider_f32<"Gain", halp::range{.min = 0., .max = 2., .init = 1.}> gain;
  } inputs;

  float operator()(float in) { return in * inputs.gain; }
};

struct TimedGain
{
  struct
  {
    struct
    {
      static constexpr auto name() { return "Frame"; }
      float value{};
      std::optional<float>* values{};
    } linear;
    halp::accurate_span<halp::val_port<"Events", float>> events;
  } inputs;

  float operator()(float in)
  {
    const auto events = inputs.events.values;
    const float gain = inputs.linear.values[4].value_or(0.f);
    if(events.size() == 2 && events[0].frame == 4 && events[1].frame == 4)
      return gain + 10.f * events[0].value + 100.f * events[1].value;
    return gain;
  }
};

struct RunsOnce
{
  halp_flag(single_exec);
  struct
  {
    halp::hslider_f32<"Level"> level;
  } inputs;
  void operator()() { }
};

//! Sends the level when pressed, and shows it at each tick
struct Events
{
  struct
  {
    halp::impulse_button<"Go"> go;
    halp::hslider_f32<"Level"> level;
  } inputs;
  struct
  {
    struct
    {
      static constexpr auto name() { return std::string_view{"Sent"}; }
      enum widget
      {
        bargraph
      };
      std::optional<float> value;
    } sent;
    halp::hbargraph_f32<"Shown"> shown;
  } outputs;
  void operator()()
  {
    if(inputs.go)
      outputs.sent.value = inputs.level.value;
    outputs.shown.value = inputs.level.value;
  }
};

//! An upstream box: what it writes in its outlet reaches the cable.
struct source_node final : ossia::nonowning_graph_node
{
  ossia::audio_outlet out;
  source_node() { m_outlets.push_back(&out); }
  std::string label() const noexcept override { return "source"; }

  //! Channel c carries c + 1 on every frame.
  void write(int channels, int frames)
  {
    out->set_channels(channels);
    for(int c = 0; c < channels; ++c)
      out->channel(c).assign(frames, double(c + 1));
  }
};

struct control_source final : ossia::nonowning_graph_node
{
  ossia::value_outlet out;
  control_source() { m_outlets.push_back(&out); }
  std::string label() const noexcept override { return "control"; }
};

struct harness
{
  ossia::execution_state state;
  ossia::token_request token;
  std::vector<std::shared_ptr<source_node>> sources;
  std::vector<std::shared_ptr<ossia::graph_edge>> edges;

  harness()
  {
    state.bufferSize = 64;
    state.sampleRate = 48000.;
    state.modelToSamplesRatio = 1.;
    state.samplesToModelRatio = 1.;
    token.prev_date = ossia::time_value{11};
    token.date = ossia::time_value{28};
    token.start_sample = 11;
    token.length_sample = 17;
  }
  ~harness()
  {
    for(auto& e : edges)
      e->clear();
  }

  //! Set up as the score executor does, on the main thread.
  template <typename T>
  std::shared_ptr<oscr::safe_node<T>> make()
  {
    auto node = std::make_shared<oscr::safe_node<T>>(64, 48000., 1);
    node->prepare(state);
    node->finish_init();
    node->audio_configuration_changed({&state});
    return node;
  }

  //! A cable from a new upstream box into the inlet.
  void connect(const std::shared_ptr<ossia::graph_node>& node, int inlet)
  {
    auto src = std::make_shared<source_node>();
    auto edge = std::make_shared<ossia::graph_edge>(
        ossia::immediate_glutton_connection{}, &src->out,
        node->root_inputs()[inlet], src, node);
    edge->init();
    sources.push_back(src);
    edges.push_back(edge);
  }

  std::shared_ptr<control_source> control(
      const std::shared_ptr<ossia::graph_node>& node, int inlet)
  {
    auto src = std::make_shared<control_source>();
    auto edge = std::make_shared<ossia::graph_edge>(
        ossia::immediate_glutton_connection{}, &src->out, node->root_inputs()[inlet], src, node);
    edge->init();
    edges.push_back(edge);
    src->request(token);
    src->out->type = ossia::val_type::LIST;
    return src;
  }

  //! One tick, with the upstream box k writing channels[k] channels, or
  //! disabled (not running) for a negative count.
  void tick(
      ossia::graph_node& node, std::vector<int> channels = {}, int ramp = 0,
      bool identical = false)
  {
    for(std::size_t k = 0; k < sources.size(); ++k)
    {
      sources[k]->disable();
      if(channels[k] >= 0)
      {
        sources[k]->request(token);
        sources[k]->write(channels[k], state.bufferSize);
        if(ramp && channels[k] > 0)
        {
          auto& ch = sources[k]->out->channel(0);
          for(int i = 0; i < token.length_sample; ++i)
            ch[token.start_sample + i] = ramp + i;
          if(identical)
            for(int c = 1; c < channels[k]; ++c)
              sources[k]->out->channel(c) = ch;
        }
      }
    }
    ossia::graph_util::init_node(node, state);
    ticking = true;
    node.run(token, ossia::exec_state_facade{&state});
    ticking = false;
    ossia::graph_util::teardown_node(node, state);
  }
};
}

TEST_CASE("an inlet without a cable keeps its channels, silent", "[ossia][audio]")
{
  harness h;
  auto node = h.make<BusAccumulator>();
  auto& fx = node->impl.effect;
  REQUIRE(fx.prepared_channels == 2);

  auto& output = node->root_outputs()[0]->cast<ossia::audio_port>();
  for(int tick = 0; tick < 6; ++tick)
  {
    CAPTURE(tick);
    h.tick(*node);
    REQUIRE(output.channels() == 2);
    for(int c = 0; c < 2; ++c)
      REQUIRE(output.channel(c)[11 + 16] == 3.);
  }
  REQUIRE(fx.prepares_while_ticking == 0);
  REQUIRE(fx.prepared_channels == 2);
}

TEST_CASE("a source that stops and starts again keeps the node's state", "[ossia][audio]")
{
  harness h;
  auto node = h.make<BusAccumulator>();
  h.connect(node, 0);
  auto& fx = node->impl.effect;
  auto& output = node->root_outputs()[0]->cast<ossia::audio_port>();

  // A disabled box upstream, or one that writes no channel, leaves the inlet
  // empty.
  int active = 0;
  for(int channels : {2, 2, -1, -1, 2, 0, 2})
  {
    CAPTURE(channels);
    h.tick(*node, {channels});
    active += channels > 0;
    REQUIRE(output.channels() == 2);
    for(int c = 0; c < 2; ++c)
    {
      REQUIRE(fx.sums[c] == 3. + active * 17 * (c + 1.));
      REQUIRE(output.channel(c)[11 + 16] == fx.sums[c]);
    }
  }
  REQUIRE(fx.prepares_while_ticking == 0);
  REQUIRE(fx.prepared_channels == 2);
}

TEST_CASE("another channel count sets the node up again in its tick", "[ossia][audio]")
{
  harness h;
  auto node = h.make<BusAccumulator>();
  h.connect(node, 0);
  auto& fx = node->impl.effect;
  auto& output = node->root_outputs()[0]->cast<ossia::audio_port>();

  struct step
  {
    int channels, prepares, layout;
  };
  // prepare() runs inside run(), on the audio thread, and starts every
  // channel over.
  int ticks_since_prepare = 0;
  for(auto [channels, prepares, layout] : {
          step{2, 0, 2},
          step{1, 1, 1},
          step{2, 2, 2},
          step{5, 3, 5},
          step{-1, 3, 5},
          step{5, 3, 5},
          step{3, 4, 3},
      })
  {
    CAPTURE(channels);
    if(prepares != fx.prepares_while_ticking)
      ticks_since_prepare = 0;
    h.tick(*node, {channels});
    ticks_since_prepare += channels > 0;
    REQUIRE(fx.prepares_while_ticking == prepares);
    REQUIRE(fx.prepared_channels == layout);
    REQUIRE(output.channels() == layout);
    if(prepares > 0)
      for(int c = 0; c < layout; ++c)
        REQUIRE(fx.sums[c] == 3. + ticks_since_prepare * 17 * (c + 1.));
  }
}

TEST_CASE("each bus has its own layout", "[ossia][audio]")
{
  harness h;
  auto node = h.make<TwoBuses>();
  h.connect(node, 0);
  h.connect(node, 1);
  auto& fx = node->impl.effect;
  REQUIRE(fx.prepared_a == 2);
  REQUIRE(fx.prepared_b == 2);

  auto& out_a = node->root_outputs()[0]->cast<ossia::audio_port>();
  auto& out_b = node->root_outputs()[1]->cast<ossia::audio_port>();

  h.tick(*node, {2, 1});
  REQUIRE(fx.prepares_while_ticking == 1);
  REQUIRE(fx.prepared_a == 2);
  REQUIRE(fx.prepared_b == 1);
  // As many channels in all as 2 + 1.
  h.tick(*node, {1, 2});
  REQUIRE(fx.prepares_while_ticking == 2);
  REQUIRE(fx.prepared_a == 1);
  REQUIRE(fx.prepared_b == 2);
  REQUIRE(out_a.channels() == 1);
  REQUIRE(out_b.channels() == 2);
  for(int c = 0; c < 2; ++c)
    REQUIRE(out_b.channel(c)[11] == c + 1.);
  h.tick(*node, {1, 2});
  h.tick(*node, {-1, 2});
  REQUIRE(fx.prepares_while_ticking == 2);
  REQUIRE(out_a.channels() == 1);
  REQUIRE(out_a.channel(0)[11] == 0.);
}

TEST_CASE("a per-channel processor keeps its controls without input", "[ossia][audio]")
{
  harness h;
  auto node = h.make<MonoGain>();
  h.connect(node, 0);
  node->control_updated_from_ui<float, 0>(0.5f);

  auto& output = node->root_outputs()[0]->cast<ossia::audio_port>();
  for(int channels : {3, -1, 0, 3})
  {
    CAPTURE(channels);
    h.tick(*node, {channels});
    REQUIRE(output.channels() == 3);
    for(int c = 0; c < 3; ++c)
      REQUIRE(output.channel(c)[11] == (channels > 0 ? 0.5 * (c + 1) : 0.));
  }
  int instances = 0;
  for(auto state : node->impl.full_state())
  {
    REQUIRE(state.inputs.gain.value == 0.5f);
    ++instances;
  }
  REQUIRE(instances == 3);
}

TEST_CASE("the last control set waits for the host, without another tick", "[ossia][audio]")
{
  harness h;
  auto node = h.make<MonoGain>();
  h.connect(node, 0);
  auto& gain = node->root_inputs()[1]->cast<ossia::value_port>();
  auto& to_host = node->control.ins_buffer;

  for(float v : {0.25f, 0.5f})
  {
    gain.write_value(v, 0);
    h.tick(*node, {2});
  }
  REQUIRE(to_host.consume());
  REQUIRE(get<0>(to_host.read_buffer()) == 0.5f);

  // Once.
  h.tick(*node, {2});
  REQUIRE(!to_host.consume());
}

TEST_CASE("a processor that runs once hands its controls over", "[ossia][control]")
{
  harness h;
  auto node = h.make<RunsOnce>();
  node->root_inputs()[0]->cast<ossia::value_port>().write_value(0.5f, 0);
  h.tick(*node);
  h.tick(*node);
  REQUIRE(node->control.ins_buffer.consume());
  REQUIRE(get<0>(node->control.ins_buffer.read_buffer()) == 0.5f);
}

TEST_CASE("an optional value stays until the host has read it", "[ossia][control]")
{
  harness h;
  auto node = h.make<Events>();
  auto& go = node->root_inputs()[0]->cast<ossia::value_port>();
  auto& level = node->root_inputs()[1]->cast<ossia::value_port>();
  auto& ins = node->control.ins_buffer;
  auto& outs = node->control.outs_buffer;

  go.write_value(ossia::impulse{}, 0);
  level.write_value(0.25f, 0);
  h.tick(*node);
  // Neither the press nor what it sent happens again
  for(float v : {0.5f, 0.75f, 1.f})
  {
    level.write_value(v, 0);
    h.tick(*node);
  }
  REQUIRE(ins.consume());
  CHECK(get<0>(ins.read_buffer()));
  CHECK(get<1>(ins.read_buffer()) == 1.f);
  REQUIRE(outs.consume());
  CHECK(get<0>(outs.read_buffer()) == std::optional{0.25f});
  CHECK(get<1>(outs.read_buffer()) == 1.f);

  // Read once, they are gone
  for(float v : {0.5f, 0.75f, 1.f})
  {
    level.write_value(v, 0);
    h.tick(*node);
    REQUIRE(ins.consume());
    CHECK(!get<0>(ins.read_buffer()));
    REQUIRE(outs.consume());
    CHECK(!get<0>(outs.read_buffer()));
  }
}

TEST_CASE(
    "Gater starts on the cable event and follows a tempo change",
    "[ossia][audio][rhythm]")
{
  harness h;
  auto node = h.make<ao::Gater>();
  h.connect(node, 0);
  auto control = [&](int index) -> ossia::value_port& {
    return node->root_inputs()[index]->cast<ossia::value_port>();
  };
  h.token.tempo = 120.;
  control(1).write_value(false, 11);
  control(1).write_value(true, 16);
  control(2).write_value(ossia::vec2f{1.f / 128, 1.f}, 11);
  control(4).write_value(0.f, 11);
  h.tick(*node, {2});
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  REQUIRE(out.channel(1)[27] == 2.);

  // 12 + 43 * 17 = 743 samples into a 750-sample step. Halving the
  // tempo doubles the remaining seven samples without restarting the gate.
  for(int i = 0; i < 43; ++i)
    h.tick(*node, {2});
  h.token.tempo = 60.;
  h.tick(*node, {2});
  REQUIRE(out.channel(1)[11 + 13] == 2.);
  REQUIRE(out.channel(1)[11 + 14] == 0.);
}

TEST_CASE(
    "Time Shaper follows its curve inlet across split audio ticks",
    "[ossia][audio][rhythm]")
{
  harness h;
  auto node = h.make<ao::TimeShaper>();
  for(auto state : node->impl.full_state())
    state.inputs.fade.value = 0.;
  h.connect(node, 0);
  // The host sends free time as seconds and the editor sends a list of segments.
  node->root_inputs()[2]->cast<ossia::value_port>().write_value(
      ossia::vec2f{0.001f, 0.f}, 11);
  const std::vector<ossia::value> descending{
      ossia::vec2f{0.f, 1.f}, ossia::vec2f{1.f, 0.f}};
  node->root_inputs()[3]->cast<ossia::value_port>().write_value(
      std::vector<ossia::value>{descending}, 11);
  h.tick(*node, {1}, 1);
  h.tick(*node, {1}, 18);
  h.tick(*node, {1}, 35);
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  REQUIRE(out.channel(0)[11 + 13] == 48.);
  REQUIRE(out.channel(0)[11 + 14] == 48.);
  REQUIRE(std::abs(out.channel(0)[11 + 15] - 47.) < 1e-5);
  REQUIRE(std::abs(out.channel(0)[11 + 16] - 46.) < 1e-5);
}

TEST_CASE(
    "Chained effects take independent step events inside a split tick",
    "[ossia][audio][rhythm]")
{
  harness h;
  auto first = h.make<ao::HalfTime>();
  for(auto state : first->impl.full_state())
    state.inputs.fade.value = 0.;
  auto second = h.make<ao::HalfTime>();
  for(auto state : second->impl.full_state())
    state.inputs.fade.value = 0.;
  h.connect(first, 0);
  auto cable = std::make_shared<ossia::graph_edge>(
      ossia::immediate_glutton_connection{}, first->root_outputs()[0],
      second->root_inputs()[0], first, second);
  cable->init();
  h.edges.push_back(cable);
  auto& a = first->root_inputs()[1]->cast<ossia::value_port>();
  auto& b = second->root_inputs()[1]->cast<ossia::value_port>();
  a.write_value(false, 11);
  a.write_value(true, 14);
  a.write_value(false, 23);
  b.write_value(false, 11);
  b.write_value(true, 18);
  b.write_value(false, 26);
  first->request(h.token);
  h.tick(*first, {2}, 1);
  ossia::graph_util::init_node(*second, h.state);
  second->run(h.token, ossia::exec_state_facade{&h.state});
  ossia::graph_util::teardown_node(*second, h.state);

  const auto& out = second->root_outputs()[0]->cast<ossia::audio_port>();
  REQUIRE(out.channel(0)[13] == 3.);
  REQUIRE(out.channel(0)[14] == 4.);
  REQUIRE(out.channel(0)[15] == 4.5);
  REQUIRE(out.channel(0)[18] == 6.);
  REQUIRE(out.channel(0)[19] == 6.25);
  REQUIRE(out.channel(0)[25] == 7.75);
  REQUIRE(out.channel(0)[26] == 16.);
  REQUIRE(out.channel(1)[26] == 2.);
}

TEST_CASE("Half Time restarts twice without bypass in a split audio tick", "[ossia][audio][rhythm]")
{
  harness h;
  auto node = h.make<ao::HalfTime>();
  for(auto state : node->impl.full_state())
    state.inputs.fade.value = 0.;
  h.connect(node, 0);
  auto& trigger = node->root_inputs()[4]->cast<ossia::value_port>();
  trigger.write_value(ossia::impulse{}, 15);
  trigger.write_value(ossia::impulse{}, 23);
  h.tick(*node, {1}, 1);
  const auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  CHECK(out.channel(0)[14] == 2.5);
  CHECK(out.channel(0)[15] == 5.);
  CHECK(out.channel(0)[22] == 8.5);
  CHECK(out.channel(0)[23] == 13.);
  CHECK(out.channel(0)[27] == 15.);
  auto& repeats = node->root_outputs()[2]->cast<ossia::value_port>().get_data();
  REQUIRE(repeats.size() == 3);
  CHECK(repeats[0].timestamp == 11);
  CHECK(repeats[1].timestamp == 15);
  CHECK(repeats[2].timestamp == 23);
  h.tick(*node, {1}, 18);
  CHECK(out.channel(0)[11] == 15.5);
}

TEST_CASE("An inspector hit and a later cable hit share a split tick", "[ossia][audio][rhythm]")
{
  harness h;
  auto node = h.make<ao::HalfTime>();
  for(auto state : node->impl.full_state())
    state.inputs.fade.value = 0.;
  h.connect(node, 0);
  h.tick(*node, {1}, 1);
  auto& trigger = node->root_inputs()[4]->cast<ossia::value_port>();
  using press = decltype(node->impl.full_state(0).inputs.trigger.value);
  node->control_updated_from_ui<press, 3>(press{std::in_place});
  trigger.write_value(ossia::impulse{}, 15);
  h.tick(*node, {1}, 18);
  const auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  CHECK(out.channel(0)[11] == 18.);
  CHECK(out.channel(0)[14] == 19.5);
  CHECK(out.channel(0)[15] == 22.);
  trigger.write_value(ossia::impulse{}, 15);
  h.tick(*node, {1}, 35);
  CHECK(out.channel(0)[11] == 28.5); // No phantom hit from the previous tick.
  CHECK(out.channel(0)[15] == 39.);
}

TEST_CASE(
    "Modulator routes a live carrier across a bus layout change",
    "[ossia][audio][rhythm]")
{
  harness h;
  auto node = h.make<ao::Modulator>();
  h.connect(node, 0);
  h.connect(node, 13);
  node->root_inputs()[14]->cast<ossia::value_port>().write_value(
      std::string{"External"}, 11);
  h.tick(*node, {2, 1}, 1);
  const auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  REQUIRE(out.channels() == 2);
  CHECK(out.channel(0)[13] == 9.);
  CHECK(out.channel(1)[13] == 6.);
  h.tick(*node, {2, 2}, 1);
  REQUIRE(out.channels() == 2);
  CHECK(out.channel(0)[13] == 9.);
  CHECK(out.channel(1)[13] == 4.);
}

TEST_CASE("Trigger Grid distinguishes button and cable in a running musical tick", "[ossia][audio][rhythm]")
{
  const bool all = GENERATE(false, true);
  harness h;
  auto node = h.make<ao::HalfTime>();
  for(auto state : node->impl.full_state())
    state.inputs.fade.value = 0.;
  h.connect(node, 0);
  const auto beat = [](int frame) { return 1. + frame / 24000.; };
  h.token.tempo = 120.;
  h.token.musical_start_position = beat(-25);
  h.token.musical_end_position = beat(-8);
  h.tick(*node, {1}, 1);
  h.token.musical_start_position = beat(-8);
  h.token.musical_end_position = beat(9);
  auto& trigger = node->root_inputs()[4]->cast<ossia::value_port>();
  node->root_inputs()[9]->cast<ossia::value_port>().write_value(
      std::string{all ? "All input" : "GUI only"}, 11);
  using press = decltype(node->impl.full_state(0).inputs.trigger.value);
  node->control_updated_from_ui<press, 3>(press{std::in_place});
  trigger.write_value(ossia::impulse{}, 15);
  h.tick(*node, {1}, 18);
  const auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  CHECK(out.channel(0)[11] == 9.5);
  CHECK(out.channel(0)[15] == (all ? 11.5 : 22.));
  CHECK(out.channel(0)[18] == (all ? 13. : 23.5));
  CHECK(out.channel(0)[19] == 26.);
  CHECK(out.channel(0)[20] == 26.5);
}

TEST_CASE("Retrigger routes Active events to individual voices", "[ossia][audio][rhythm][voices]")
{
  harness h;
  auto node = h.make<ao::Retrigger>();
  h.connect(node, 0);
  auto src = std::make_shared<control_source>();
  auto edge = std::make_shared<ossia::graph_edge>(
      ossia::immediate_glutton_connection{}, &src->out, node->root_inputs()[1], src, node);
  edge->init();
  h.edges.push_back(edge);
  src->request(h.token);
  for(auto state : node->impl.full_state())
  {
    // During capture Wet is silent; bypass passes the channel number.
    state.inputs.routing.value = state.inputs.routing.Wet;
    state.inputs.fade.value = 0.;
  }
  h.token.tempo = 120.;
  node->root_inputs()[2]->cast<ossia::value_port>().write_value(ossia::vec2f{.25f, 1.f}, 11);
  src->out->write_value(ossia::vec2f{1.f, 0.f}, 15);
  src->out->write_value(std::vector<ossia::value>{false, true}, 21);
  src->out->write_value(std::vector<ossia::value>{}, 24);
  src->out->write_value(std::string{"invalid"}, 25);
  h.tick(*node, {2});
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  REQUIRE(out.channels() == 2);
  auto check = [&](int frame, double l, double r) {
    CAPTURE(frame);
    CHECK(out.channel(0)[frame] == l);
    CHECK(out.channel(1)[frame] == r);
  };
  for(auto state : node->impl.full_state())
  {
    CHECK(state.inputs.initial.sync);
    CHECK(state.inputs.initial.value == .5f);
  }
  check(14, 0., 0.);
  check(15, 0., 2.);
  check(20, 0., 2.);
  check(21, 1., 0.);
  check(27, 1., 0.);
  src->disable();
  h.tick(*node, {2});
  check(11, 1., 0.);
  node->control_updated_from_ui<bool, 0>(true);
  h.tick(*node, {2});
  check(11, 0., 0.);
  // An event in the next slice must not change the persistent toggle yet.
  auto& active = node->root_inputs()[1]->cast<ossia::value_port>();
  active.write_value(ossia::vec2f{0.f, 1.f}, 28);
  h.tick(*node, {2});
  check(27, 0., 0.);
}

TEST_CASE("Voice controls extend the last value and still broadcast scalars", "[ossia][audio][voices]")
{
  harness h;
  auto node = h.make<MonoGain>();
  h.connect(node, 0);
  auto& gain = node->root_inputs()[1]->cast<ossia::value_port>();
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  auto check = [&](ossia::value value, std::initializer_list<double> expected) {
    gain.write_value(std::move(value), 11);
    h.tick(*node, {int(expected.size())});
    REQUIRE(out.channels() == expected.size());
    int c = 0;
    for(double sample : expected)
      CHECK(out.channel(c++)[11] == sample);
  };
  check(ossia::vec2f{.5f, 1.f}, {.5});
  check(ossia::vec3f{1.f, .5f, 0.f}, {1., 1., 0., 0.});
  check(ossia::vec4f{0.f, 1.f, .5f, .25f}, {0., 2., 1.5, 1.});
  check(std::vector<ossia::value>{.5f, 1.f}, {.5, 2., 3., 4.});
  check(std::vector<ossia::value>{}, {.5, 2., 3., 4.});
  check(.25f, {.25, .5});
}

TEST_CASE("Linear and span events have independent voice storage", "[ossia][audio][voices]")
{
  harness h;
  auto node = h.make<TimedGain>();
  h.connect(node, 0);
  auto& gain = node->root_inputs()[1]->cast<ossia::value_port>();
  auto& events = node->root_inputs()[2]->cast<ossia::value_port>();
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  for(int n : {2, 1, 3})
  {
    gain.write_value(ossia::vec3f{1, 2, 3}, 15);
    events.write_value(ossia::vec3f{4, 5, 6}, 15);
    events.write_value(ossia::vec3f{7, 8, 9}, 15);
    h.tick(*node, {n});
    REQUIRE(out.channels() == n);
    for(int c = 0; c < n; ++c)
      CHECK(out.channel(c)[11] == 741. + 111. * c);
    h.tick(*node, {n});
    for(int c = 0; c < n; ++c)
      CHECK(out.channel(c)[11] == 0.);
  }
}

namespace
{
struct VoiceClock
{
  struct
  {
    halp::time_chooser<"Duration", halp::range{0., 8., .5}, halp::bar_sync::pulse> duration;
    halp::grid_chooser<"Grid"> grid;
  } inputs;

  float operator()(float in)
  {
    return in * inputs.duration.value + inputs.grid.value.offset;
  }
};

enum class Wave { Sine, Square, Saw };
struct VoiceChoice
{
  struct
  {
    halp::combobox_t<"Wave", Wave> wave;
    halp::string_enum_t<Wave, "Shape"> shape;
    struct
    {
      static constexpr auto name() { return "Routing"; }
      enum widget { combobox };
      struct range
      {
        std::pair<std::string_view, int> values[3]{{"First", 0}, {"Second", 7}, {"Last", 1}};
        int init{};
      };
      int value{};
    } routing;
    halp::dynamic_combobox<"Index"> index;
    halp::folder_combobox<"File"> file;
  } inputs;

  float operator()(float in)
  {
    return in * (100 * int(inputs.wave.value) + 10 * (inputs.shape.value == "Square")
                 + inputs.routing.value);
  }
};
}

TEST_CASE("Duration and grid keep their shape and tempo per voice", "[ossia][audio][voices]")
{
  using list = std::vector<ossia::value>;
  harness h;
  auto node = h.make<VoiceClock>();
  h.connect(node, 0);
  auto& duration = node->root_inputs()[1]->cast<ossia::value_port>();
  auto& grid = node->root_inputs()[2]->cast<ossia::value_port>();
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  auto inputs = [&](int i) -> auto& { return node->impl.full_state(i).inputs; };
  h.token.tempo = 120.;
  auto times = h.control(node, 1);
  auto grids = h.control(node, 2);
  times->out->write_value(list{ossia::vec2f{.25f, 3}, list{.125f, 0}}, 11);
  grids->out->write_value(list{list{2, 2, -.25f}, ossia::vec3f{.5f, 3, .25f}}, 11);
  h.tick(*node, {3});
  times->disable();
  grids->disable();
  CHECK(out.channel(0)[11] == .25);
  CHECK(out.channel(1)[11] == .5);
  CHECK(out.channel(2)[11] == .625);
  CHECK(inputs(0).duration.sync);
  CHECK_FALSE(inputs(0).duration.bar_sync);
  CHECK_FALSE(inputs(1).duration.sync);
  CHECK(inputs(0).grid.value.unit == halp::grid_unit::bars);
  CHECK(inputs(2).grid.value.unit == halp::grid_unit::period);
  h.token.tempo = 60.;
  h.tick(*node, {3});
  CHECK(out.channel(0)[11] == .75);
  CHECK(out.channel(1)[11] == .5);
  CHECK(out.channel(2)[11] == .625);
  duration.write_value(list{list{}, list{.125f, 2}}, 11);
  grid.write_value(list{.25f, 1}, 11);
  h.tick(*node, {2});
  CHECK_FALSE(inputs(0).duration.bar_sync);
  CHECK(inputs(1).duration.bar_sync);
  CHECK(inputs(1).duration.sync);
  CHECK(inputs(1).grid.value == halp::grid_value::note(.25));
  h.tick(*node, {1});
  h.tick(*node, {3});
  h.token.tempo = 120.;
  h.tick(*node, {3});
  for(int i = 0; i < 3; ++i)
    CHECK(out.channel(i)[11] == .5 * (i + 1));
  duration.write_value(list{.125f, 1}, 11);
  grid.write_value(.5f, 11);
  h.tick(*node, {2});
  for(int i = 0; i < 2; ++i)
  {
    CHECK(inputs(i).duration.bar_sync);
    CHECK(inputs(i).duration.value == .25f);
    CHECK(inputs(i).grid.value == halp::grid_value::seconds(.5));
  }
  duration.write_value(list{list{.125f, 3}, list{.5f, 2}}, 11);
  grid.write_value(list{list{1, -1}, list{0, 0}}, 11);
  duration.write_value(list{list{"bad", 0}, list{}}, 13);
  grid.write_value(list{list{.5f, 1e30f}, list{}}, 13);
  h.tick(*node, {2});
  CHECK(inputs(0).grid.value.unit == halp::grid_unit::parent);
  CHECK(inputs(1).grid.value.none());
  CHECK_FALSE(inputs(0).duration.bar_sync);
  CHECK(inputs(1).duration.bar_sync);
  h.token.tempo = 240.;
  h.tick(*node, {2});
  CHECK(out.channel(0)[11] == .125);
  CHECK(out.channel(1)[11] == 1.);
  duration.write_value(.375f, 11);
  grid.write_value(ossia::vec3f{.25f, 1, -.125f}, 11);
  h.tick(*node, {2});
  for(int i = 0; i < 2; ++i)
  {
    CHECK_FALSE(inputs(i).duration.sync);
    CHECK(inputs(i).duration.value == .375f);
    CHECK(inputs(i).grid.value.offset == -.125);
  }
}

TEST_CASE("Voice choices resolve names, positions and stored elements", "[ossia][audio][voices]")
{
  using list = std::vector<ossia::value>;
  harness h;
  auto node = h.make<VoiceChoice>();
  h.connect(node, 0);
  auto& wave = node->root_inputs()[1]->cast<ossia::value_port>();
  auto& shape = node->root_inputs()[2]->cast<ossia::value_port>();
  auto& routing = node->root_inputs()[3]->cast<ossia::value_port>();
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  auto waves = h.control(node, 1);
  auto shapes = h.control(node, 2);
  auto routes = h.control(node, 3);
  waves->out->write_value(list{"Saw", "1"}, 11);
  shapes->out->write_value(list{1, "Saw"}, 11);
  routes->out->write_value(list{1, "Second"}, 11);
  node->root_inputs()[4]->cast<ossia::value_port>().write_value(list{4, "12"}, 11);
  node->root_inputs()[5]->cast<ossia::value_port>().write_value(list{"kick.wav", 3}, 11);
  h.tick(*node, {3});
  CHECK(node->impl.full_state(0).inputs.index.value == 4);
  CHECK(node->impl.full_state(1).inputs.index.value == 12);
  CHECK(node->impl.full_state(0).inputs.file.value == "kick.wav");
  CHECK(node->impl.full_state(2).inputs.file.index() == 3);
  waves->disable();
  shapes->disable();
  routes->disable();
  CHECK(out.channel(0)[11] == 211.);
  CHECK(out.channel(1)[11] == 214.);
  CHECK(out.channel(2)[11] == 321.);
  wave.write_value(ossia::vec2f{1.f, 2.f}, 11);
  shape.write_value(list{"Sine", "1"}, 11);
  routing.write_value(list{"7", "unknown"}, 11);
  h.tick(*node, {2});
  CHECK(out.channel(0)[11] == 107.);
  CHECK(out.channel(1)[11] == 434.);
}

namespace
{
struct TimedChoice
{
  struct
  {
    halp::accurate<halp::combobox_t<"Wave", Wave>> wave;
    struct
    {
      halp__enum_combobox("Shape", Sine, Sine, Square, Saw)
      std::optional<enum_type>* values{};
    } shape;
    halp::accurate_span<halp::enum_t<Wave, "Mode">> mode;
  } inputs;

  float operator()(float in)
  {
    auto& [wave, shape, mode] = inputs;
    if(wave.values.size() != 1 || wave.values.begin()->first != 4
       || !shape.values[4] || shape.values[7] || mode.values.size() != 1
       || mode.values[0].frame != 4)
      return -1.f;
    return in * (100 * int(wave.values.begin()->second) + 10 * int(*shape.values[4])
                 + int(mode.values[0].value));
  }
};
}

TEST_CASE("Invalid choices never insert default events into a split tick", "[ossia][audio][voices]")
{
  using list = std::vector<ossia::value>;
  harness h;
  auto node = h.make<TimedChoice>();
  h.connect(node, 0);
  for(int i = 1; i <= 3; ++i)
  {
    auto& port = node->root_inputs()[i]->cast<ossia::value_port>();
    port.write_value(list{"Square", "2"}, 15);
    port.write_value(list{"unknown", "-"}, 18);
    port.write_value(0, 29);
  }
  h.tick(*node, {2});
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  CHECK(out.channel(0)[11] == 111.);
  CHECK(out.channel(1)[11] == 444.);
  for(int i = 0; i < 2; ++i)
  {
    auto& ports = node->impl.full_state(i).inputs;
    CHECK(int(ports.wave.value) == i + 1);
    CHECK(int(ports.shape.value) == i + 1);
    CHECK(int(ports.mode.value) == i + 1);
  }
}

TEST_CASE("Trigger masks skip silent and missing voices in a split audio tick", "[ossia][voices]")
{
  harness h;
  auto node = h.make<ao::Retrigger>();
  h.connect(node, 0);
  auto triggers = h.control(node, 7);
  using list = std::vector<ossia::value>;
  triggers->out->write_value(ossia::vec2f{1, 0}, 15);
  triggers->out->write_value(list{list{}, ossia::impulse{}}, 21);
  triggers->out->write_value(list{false, 0}, 23);
  triggers->out->write_value(list{}, 26);
  h.tick(*node, {3});
  auto position = [&](int i) { return node->impl.full_state(i).effect.position; };
  CHECK(position(0) == 13);
  CHECK(position(1) == 7);
  CHECK(position(2) == 17);
  triggers->out->clear();
  triggers->out->write_value(ossia::impulse{}, 25);
  h.tick(*node, {3});
  for(int i = 0; i < 3; ++i)
    CHECK(position(i) == 3);
}

TEST_CASE("Voice Distribute routes every event through a cable to independent capture heads", "[ossia][voices]")
{
  harness h;
  auto route = h.make<ao::VoiceDistribute>();
  auto fx = h.make<ao::Retrigger>();
  h.connect(fx, 0);
  auto cable = std::make_shared<ossia::graph_edge>(
      ossia::immediate_glutton_connection{}, route->root_outputs()[0],
      fx->root_inputs()[7], route, fx);
  cable->init();
  h.edges.push_back(cable);
  route->request(h.token);
  auto& input = route->root_inputs()[0]->cast<ossia::value_port>();
  for(int frame : {10, 15, 15, 23, 28})
    input.write_value(ossia::impulse{}, frame);
  h.tick(*route, {-1});
  const auto& masks = route->root_outputs()[1]->cast<ossia::value_port>().get_data();
  REQUIRE(masks.size() == 3);
  CHECK(masks[0].timestamp == 15);
  CHECK(masks[1].timestamp == 15);
  CHECK(masks[2].timestamp == 23);
  CHECK(masks[0].value == ossia::value{ao::voice::List{1, 0}});
  CHECK(masks[1].value == ossia::value{ao::voice::List{0, 1}});
  CHECK(masks[2].value == masks[0].value);
  h.tick(*fx, {2});
  CHECK(fx->impl.full_state(0).effect.position == 5);
  CHECK(fx->impl.full_state(1).effect.position == 13);
}

TEST_CASE("Voice Spread keeps repeated values and offsets and drives a mono processor", "[ossia][voices]")
{
  harness h;
  auto spread = h.make<ao::VoiceSpread>();
  auto gain = h.make<MonoGain>();
  h.connect(gain, 0);
  auto cable = std::make_shared<ossia::graph_edge>(
      ossia::immediate_glutton_connection{}, spread->root_outputs()[0],
      gain->root_inputs()[1], spread, gain);
  cable->init();
  h.edges.push_back(cable);
  spread->request(h.token);
  auto& input = spread->root_inputs()[0]->cast<ossia::value_port>();
  input.write_value(.25f, 15);
  input.write_value(.25f, 15);
  input.write_value(.5f, 23);
  input.write_value(.75f, 28);
  h.tick(*spread, {-1});
  auto& values = spread->root_outputs()[0]->cast<ossia::value_port>();
  auto& data = values.get_data();
  REQUIRE(data.size() == 3);
  CHECK(data[0].timestamp == 15);
  CHECK(data[1].timestamp == 15);
  CHECK(data[2].timestamp == 23);
  CHECK(data[0].value == ossia::value{ao::voice::List{.25f, 1.f}});
  CHECK(data[1].value == data[0].value);
  CHECK(data[2].value == ossia::value{ao::voice::List{.5f, 1.f}});
  h.tick(*gain, {2});
  const auto& out = gain->root_outputs()[0]->cast<ossia::audio_port>();
  CHECK(out.channel(0)[11] == .5);
  CHECK(out.channel(1)[11] == 2.);
  values.clear();
  h.tick(*spread, {-1});
  CHECK(data.empty());
}

TEST_CASE("Sparse control events distinguish a zero from an absent slot", "[ossia][voices]")
{
  harness h;
  auto gain = h.make<MonoGain>();
  h.connect(gain, 0);
  auto source = h.control(gain, 1);
  using list = ao::voice::List;
  source->out->write_value(list{.75f, .5f}, 11);
  source->out->write_value(list{list{}, 0.f}, 15);
  h.tick(*gain, {2});
  const auto& out = gain->root_outputs()[0]->cast<ossia::audio_port>();
  CHECK(out.channel(0)[11] == .75);
  CHECK(out.channel(1)[11] == 0.);
}

namespace
{
struct VoiceEvents
{
  struct
  {
    halp::toggle<"Hold"> hold;
    struct
    {
      static constexpr auto name() { return "Optional"; }
      std::optional<float> value;
    } level;
    struct
    {
      static constexpr auto name() { return "Press"; }
      struct hit { };
      std::optional<hit> value;
    } press;
  } inputs;
  float operator()(float in)
  {
    return inputs.level.value.value_or(-1.f) + 10.f * inputs.hold.value
           + 100.f * inputs.press.value.has_value();
  }
};
}

TEST_CASE("A sparse press releases only its own voice; optional zero is an event", "[ossia][voices]")
{
  harness h;
  auto node = h.make<VoiceEvents>();
  h.connect(node, 0);
  auto hold = h.control(node, 1);
  auto level = h.control(node, 2);
  auto press = h.control(node, 3);
  using list = ao::voice::List;
  hold->out->write_value(list{true, false, false}, 11);
  h.tick(*node, {3});
  hold->out->clear();
  hold->out->write_value(list{list{}, ossia::impulse{}, list{}}, 11);
  level->out->write_value(list{list{}, 0.f}, 11);
  press->out->write_value(list{0, 1}, 11);
  h.tick(*node, {3});
  const auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  CHECK(out.channel(0)[11] == 9.);
  CHECK(out.channel(1)[11] == 110.);
  CHECK(out.channel(2)[11] == -1.);
  hold->disable();
  level->disable();
  press->disable();
  h.tick(*node, {3});
  CHECK(out.channel(0)[11] == 9.);
  CHECK(out.channel(1)[11] == -1.);
  CHECK(out.channel(2)[11] == -1.);
}

TEST_CASE("Reset and Reroll take effect at the command frame, not at tick start", "[ossia][voices]")
{
  harness h;
  auto route = h.make<ao::VoiceDistribute>();
  auto& input = route->root_inputs()[0]->cast<ossia::value_port>();
  for(int frame : {13, 16, 20, 23})
    input.write_value(ossia::impulse{}, frame);
  auto& reset = route->root_inputs()[8]->cast<ossia::value_port>();
  reset.write_value(ossia::impulse{}, 16);
  reset.write_value(ossia::impulse{}, 22);
  h.tick(*route, {-1});
  const auto& masks = route->root_outputs()[1]->cast<ossia::value_port>().get_data();
  REQUIRE(masks.size() == 4);
  for(int i = 0; i < 4; ++i)
    CHECK(masks[i].value == ossia::value{ao::voice::List{int(i != 2), int(i == 2)}});

  auto spread = h.make<ao::VoiceSpread>();
  spread->root_inputs()[2]->cast<ossia::value_port>().write_value("Random", 11);
  auto& bangs = spread->root_inputs()[15]->cast<ossia::value_port>();
  bangs.write_value(ossia::impulse{}, 15);
  bangs.write_value(ossia::impulse{}, 19);
  auto& base = spread->root_inputs()[0]->cast<ossia::value_port>();
  base.write_value(.5f, 13);
  base.write_value(.5f, 19);
  h.tick(*spread, {-1});
  const auto& values = spread->root_outputs()[0]->cast<ossia::value_port>().get_data();
  REQUIRE(values.size() == 3);
  CHECK(values[0].timestamp == 13);
  CHECK(values[1].timestamp == 15);
  CHECK(values[2].timestamp == 19);
  CHECK(values[0].value != values[1].value);
  CHECK(values[1].value != values[2].value);
}

TEST_CASE("Held values are independent snapshots; resets clear them at their frame", "[ossia][voices]")
{
  harness h;
  auto route = h.make<ao::VoiceDistribute>();
  auto& input = route->root_inputs()[0]->cast<ossia::value_port>();
  input.write_value(.36f, 13);
  input.write_value(.5f, 13);
  input.write_value(ossia::impulse{}, 15);
  input.write_value(.1f, 17);
  input.write_value(.8f, 19);
  auto& reset = route->root_inputs()[8]->cast<ossia::value_port>();
  reset.write_value(ossia::impulse{}, 19);
  reset.write_value(ossia::impulse{}, 24);
  h.tick(*route, {-1});
  const auto& events = route->root_outputs()[0]->cast<ossia::value_port>().get_data();
  REQUIRE(events.size() == 8);
  using list = ao::voice::List;
  auto check = [&](int index, int frame, list expected) {
    CHECK(events[index].timestamp == frame);
    CHECK(events[index].value == ossia::value{expected});
  };
  check(0, 11, {0.f, 0.f});
  check(1, 13, {.36f, 0.f});
  check(2, 13, {.36f, .5f});
  check(3, 15, {ossia::impulse{}, list{}});
  check(4, 17, {.36f, .1f});
  check(5, 19, {0.f, 0.f});
  check(6, 19, {.8f, 0.f});
  check(7, 24, {0.f, 0.f});
  CHECK(route->root_outputs()[1]->cast<ossia::value_port>().get_data().size() == 5);
}

TEST_CASE("Beat Juggler receives MIDI within a split tick on both channels", "[ossia][audio][midi]")
{
  harness h;
  auto node = h.make<ao::BeatJuggler>();
  h.connect(node, 0);
  h.tick(*node, {2});
  ossia::midi_port* midi{};
  for(auto* port : node->root_inputs())
    if(auto* bus = port->target<ossia::midi_port>())
      midi = bus;
  REQUIRE(midi);
  auto send = [&](int sample, uint8_t status, uint8_t note, uint8_t velocity) {
    libremidi::message msg;
    msg.bytes = {status, note, velocity};
    msg.timestamp = sample;
    midi->messages.push_back(libremidi::ump_from_midi1(msg));
  };
  auto& input = node->root_inputs()[0]->cast<ossia::audio_port>();
  input.set_channels(2);
  for(int c = 0; c < 2; ++c)
  {
    input.channel(c).assign(64, 0.);
    auto& fx = node->impl.effect[c];
    fx.inputs.grid.value = .001;
    fx.inputs.grid.sync = false;
    fx.inputs.fade.value = 0.;
    // The write head points to the last recorded frame, not the next free slot.
    fx.tape.available = fx.tape.write = 191;
    for(int i = 0; i < 192; ++i)
      fx.tape.record(i, (c + 1) * (1. + i));
  }
  send(10, 0x91, 38, 127);
  send(15, 0x91, 37, 127);
  send(16, 0x90, 38, 127);
  send(17, 0x91, 38, 0);
  send(18, 0x81, 37, 127);
  send(19, 0x91, 52, 127);
  send(28, 0x91, 38, 127);
  node->run(h.token, {&h.state});
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  for(int c = 0; c < 2; ++c)
  {
    CHECK(node->impl.effect[c].number == 3);
    CHECK(out.channel(c)[14] == (c + 1) * 148.);
    // Pads two and three start at frames 48 and 96, irrespective of the
    // sub-block offset of each MIDI hit.
    CHECK(out.channel(c)[15] == (c + 1) * 49.);
    CHECK(out.channel(c)[16] == (c + 1) * 97.);
    CHECK(out.channel(c)[27] == (c + 1) * 108.);
  }
}

TEST_CASE("Scratch: a cabled Position starts on its sample without Hold", "[ossia][audio][scratch]")
{
  harness h;
  auto node = h.make<ao::Scratch>();
  h.connect(node, 0);
  auto positions = h.control(node, 3);
  positions->out->type = ossia::val_type::FLOAT;
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  auto& fx = node->impl.effect.front();
  fx.inputs.time.value = 9.f / 48000;
  fx.inputs.time.sync = false;
  fx.inputs.glide.value = 4.f / 48000;
  fx.inputs.fade.value = 0.;
  h.tick(*node, {1}, 1);
  REQUIRE_FALSE(fx.inputs.touch.value);
  CHECK(out.channel(0)[11] == 1.);
  CHECK(fx.outputs.position.value == .5f);
  // At sample 15, the previous nine samples are 13..21. Travel from
  // the centre (17) to the end (21), then return to the current input.
  positions->out->write_value(1.f, 15);
  h.tick(*node, {1}, 18);
  CHECK(out.channel(0)[14] == 21.);
  CHECK(out.channel(0)[15] == 18.);
  CHECK(out.channel(0)[18] == 21.);
  CHECK(out.channel(0)[19] == 26.);
  CHECK(fx.outputs.position.value == 1.f);
  CHECK_FALSE(fx.inputs.touch.value);
}

TEST_CASE("Shuffler and Scatter spread seeded slice decisions, not the audio clock", "[ossia][audio][spread]")
{
  const auto exercise = []<typename Effect>() {
    harness h;
    auto node = h.make<Effect>();
    h.connect(node, 0);
    auto spread = h.control(node, node->root_inputs().size() - 1);
    spread->out->type = ossia::val_type::FLOAT;
    auto& out = node->root_outputs()[0]->template cast<ossia::audio_port>();
    auto setup = [&] {
      for(auto& fx : node->impl.effect)
      {
        auto& p = fx.inputs;
        p.fade.value = p.repeat.value = p.pitch.value = p.reverse.value = 0.;
        if constexpr(std::is_same_v<Effect, ao::Shuffler>)
        {
          p.minimum.sync = p.maximum.sync = p.range.sync = false;
          p.minimum.value = p.maximum.value = 8.f / 48000;
          p.range.value = 128.f / 48000;
          p.shuffle.value = 1.;
        }
        else
        {
          p.grid.sync = false;
          p.grid.value = 8.f / 48000;
          p.chance.value = 1.;
          p.lookBack.value = 16;
        }
      }
    };
    setup();
    int start = 1;
    auto run = [&](float value, int blocks, int channels) {
      spread->out->clear();
      spread->out->write_value(value, h.token.start_sample);
      int different{}, offGrid{};
      for(int n = 0; n < blocks; ++n)
      {
        h.tick(*node, {channels}, start, true);
        start += h.token.length_sample;
        spread->out->clear();
        for(int i = 0; i < h.token.length_sample; ++i)
        {
          const int frame = i + h.token.start_sample;
          for(int c = 1; c < channels; ++c)
          {
            const auto delta = out.channel(c)[frame] - out.channel(0)[frame];
            different += (delta != 0.);
            offGrid += (std::fmod(delta, 8.) != 0.);
          }
        }
      }
      CHECK(offGrid == 0);
      return different;
    };
    CHECK(run(0.f, 16, 2) == 0);
    const int partial = run(.5f, 256, 2);
    const int full = run(1.f, 256, 2);
    CAPTURE(partial, full);
    CHECK(partial > 0);
    CHECK(partial < full);
    CHECK(full > 256 * 14);
    CHECK(run(0.f, 16, 2) == 0);
    run(0.f, 1, 1);
    run(0.f, 1, 3);
    setup();
    CHECK(run(1.f, 32, 3) > 32 * 17);
  };
  SECTION("Shuffler") { exercise.template operator()<ao::Shuffler>(); }
  SECTION("Scatter") { exercise.template operator()<ao::Scatter>(); }
}

TEST_CASE("Beat Juggler: one Pad cable carries timed scalar and per-voice hits", "[ossia][audio][pad]")
{
  harness h;
  auto node = h.make<ao::BeatJuggler>();
  h.connect(node, 0);
  auto pads = h.control(node, 11);
  h.tick(*node, {2});
  auto& out = node->root_outputs()[0]->cast<ossia::audio_port>();
  for(int c = 0; c < 2; ++c)
  {
    auto& fx = node->impl.effect[c];
    fx.inputs.grid.value = .001;
    fx.inputs.grid.sync = false;
    fx.inputs.fade.value = 0.;
    fx.inputs.bankSize.value = 4;
    fx.inputs.fixed.value = true;
    fx.tape.available = fx.tape.write = 191;
    for(int i = 0; i < 192; ++i)
      fx.tape.record(i, (c + 1) * (1. + i));
  }
  auto hit = [&](ossia::value v, double l, double r) {
    CAPTURE(v);
    pads->out->clear();
    pads->out->type = v.get_type();
    pads->out->write_value(v, 15);
    h.tick(*node, {2});
    CHECK(out.channel(0)[15] == l);
    CHECK(out.channel(1)[15] == 2 * r);
  };
  using list = ao::voice::List;
  hit(2, 97, 97);
  hit(2.f, 97, 97);
  hit(list{1, 3.75f}, 145, 49);
  hit(list{list{}, 4}, 162, 1);
  hit(ossia::vec2f{2.f, 1.f}, 97, 145);
  hit(list{3}, 49, 162);
  hit(list{0, 5}, 66, 179);
  hit(list{}, 83, 148);
}
