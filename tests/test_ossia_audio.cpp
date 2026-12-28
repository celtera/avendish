#include "../examples/Advanced/Audio/Gater.hpp"
#include "../examples/Advanced/Audio/HalfTime.hpp"
#include "../examples/Advanced/Audio/TimeShaper.hpp"
#include "../examples/Advanced/Audio/Modulator.hpp"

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

  //! One tick, with the upstream box k writing channels[k] channels, or
  //! disabled (not running) for a negative count.
  void tick(ossia::graph_node& node, std::vector<int> channels = {}, int ramp = 0)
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
  node->impl.inputs().fade.value = 0.;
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
  first->impl.inputs().fade.value = 0.;
  auto second = h.make<ao::HalfTime>();
  second->impl.inputs().fade.value = 0.;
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
  node->impl.inputs().fade.value = 0.;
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
  node->impl.inputs().fade.value = 0.;
  h.connect(node, 0);
  h.tick(*node, {1}, 1);
  auto& trigger = node->root_inputs()[4]->cast<ossia::value_port>();
  using press = decltype(node->impl.inputs().trigger.value);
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
  node->impl.inputs().fade.value = 0.;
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
  using press = decltype(node->impl.inputs().trigger.value);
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
