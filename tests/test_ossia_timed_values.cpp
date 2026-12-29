#include <ossia/dataflow/execution_state.hpp>
#include <ossia/dataflow/graph/graph_utils.hpp>
#include <ossia/dataflow/graph_edge.hpp>

#include <avnd/binding/ossia/data_node.hpp>
#include <avnd/binding/ossia/poly_audio_node.hpp>
#include <avnd/binding/ossia/mono_audio_node.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <halp/controls.hpp>
#include <halp/sample_accurate_controls.hpp>
#include <libremidi/detail/conversion.hpp>

#include "../examples/Advanced/MidiScaler/ArrayToMidi.hpp"

#include <cstdlib>
#include <memory>
#include <new>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

// The node receives its messages through a cable, as in libossia's graph:
// init_node() copies the upstream outlet into the inlet, run() is called for
// each slice of the buffer, teardown_node() empties the inlet.
namespace
{
//! Allocations made while the node runs, i.e. on the audio thread.
bool ticking = false;
int allocations = 0;

struct received
{
  float value;
  int frame;
};

//! The same port without halp, and without the counter.
struct plain_port
{
  static constexpr auto name() { return "In"; }
  struct timed
  {
    float value;
    int frame;
  };
  float value{};
  std::span<timed> values;
};

template <typename Port>
struct Receiver
{
  static constexpr auto name() { return "Receiver"; }
  struct
  {
    Port in;
  } inputs;
  struct
  {
  } outputs;

  //! What each run got, copied out to storage reserved beforehand.
  struct slice
  {
    std::size_t first, count;
    int dropped;
    float latest;
  };
  std::vector<received> log;
  std::vector<slice> slices;

  Receiver()
  {
    log.reserve(100000);
    slices.reserve(100);
  }

  void operator()(int)
  {
    int dropped = 0;
    if constexpr(!std::is_same_v<Port, plain_port>)
      dropped = inputs.in.dropped;
    slices.push_back(
        {log.size(), inputs.in.values.size(), dropped, float(inputs.in.value)});
    for(const auto& v : inputs.in.values)
      log.push_back({float(v.value), int(v.frame)});
  }
};

using halp_port = halp::accurate_span<halp::val_port<"In", float>>;

//! Counts how often it is told of a new value.
struct CountingReceiver
{
  static constexpr auto name() { return "Counting receiver"; }
  struct
  {
    struct : plain_port
    {
      void update(CountingReceiver& self) { self.updates++; }
    } in;
  } inputs;
  struct
  {
  } outputs;

  int updates{};
  void operator()(int) { }
};

//! One instance per channel: they all read the same log.
struct MonoReceiver
{
  static constexpr auto name() { return "Mono receiver"; }
  struct
  {
    halp_port in;
  } inputs;
  struct
  {
  } outputs;

  std::size_t count{};
  float operator()(float v)
  {
    count = inputs.in.values.size();
    return v;
  }
};

struct source_node final : ossia::nonowning_graph_node
{
  ossia::value_outlet out;
  source_node() { m_outlets.push_back(&out); }
  std::string label() const noexcept override { return "source"; }
};

template <typename T>
struct rig
{
  static constexpr int buffer_size = 512;
  ossia::execution_state state;
  std::shared_ptr<oscr::safe_node<T>> node;
  std::shared_ptr<source_node> source = std::make_shared<source_node>();
  std::shared_ptr<ossia::graph_edge> edge;

  explicit rig(int inlet = 0)
  {
    state.bufferSize = buffer_size;
    state.sampleRate = 48000.;
    state.modelToSamplesRatio = 1.;
    state.samplesToModelRatio = 1.;

    node = std::make_shared<oscr::safe_node<T>>(buffer_size, 48000., 1);
    node->prepare(state);
    node->finish_init();
    node->audio_configuration_changed({&state});

    edge = std::make_shared<ossia::graph_edge>(
        ossia::immediate_glutton_connection{}, &source->out,
        node->root_inputs()[inlet], source, node);
    edge->init();
  }
  ~rig() { edge->clear(); }

  void send(ossia::value value, int64_t timestamp)
  {
    source->out->write_value(std::move(value), timestamp);
  }

  struct slice
  {
    int start, frames;
  };
  void tick(std::initializer_list<slice> slices)
  {
    tick(slices, [] {});
  }
  //! `check` sees the outlets before they are emptied
  void tick(std::initializer_list<slice> slices, auto check)
  {
    source->request(token({0, buffer_size}));
    ossia::graph_util::init_node(*node, state);
    allocations = 0;
    ticking = true;
    for(auto s : slices)
      node->run(token(s), ossia::exec_state_facade{&state});
    ticking = false;
    check();
    ossia::graph_util::teardown_node(*node, state);
    source->out->clear();
    source->disable();
  }

  static ossia::token_request token(slice s)
  {
    ossia::token_request t;
    t.prev_date = ossia::time_value{s.start};
    t.date = ossia::time_value{s.start + s.frames};
    t.start_sample = s.start;
    t.length_sample = s.frames;
    return t;
  }
};
}

void* operator new(std::size_t n)
{
  if(ticking)
    allocations++;
  if(void* p = std::malloc(n ? n : 1))
    return p;
  throw std::bad_alloc{};
}
void operator delete(void* p) noexcept
{
  std::free(p);
}
void operator delete(void* p, std::size_t) noexcept
{
  std::free(p);
}

TEST_CASE("more messages than frames are all received", "[ossia][timed]")
{
  rig<Receiver<halp_port>> r;
  auto& fx = r.node->impl.effect;
  for(int i = 0; i < 600; i++)
    r.send(float(i), i * 512 / 600);
  r.tick({{0, 512}});

  REQUIRE(allocations == 0);
  REQUIRE(fx.log.size() == 600);
  for(int i = 0; i < 600; i++)
  {
    REQUIRE(fx.log[i].value == i);
    REQUIRE(fx.log[i].frame == i * 512 / 600);
  }
  REQUIRE(fx.slices[0].dropped == 0);
}

TEMPLATE_TEST_CASE(
    "a burst beyond the capacity does not allocate", "[ossia][timed]", halp_port,
    plain_port)
{
  rig<Receiver<TestType>> r;
  auto& fx = r.node->impl.effect;
  constexpr int sent = 5000;
  for(int i = 0; i < sent; i++)
    r.send(float(i), i * 512 / sent);
  r.tick({{0, 512}});

  REQUIRE(allocations == 0);
  const auto kept = fx.slices[0].count;
  REQUIRE(kept >= 1024);
  REQUIRE(kept < sent);
  // The first ones, in order, then the latest
  for(std::size_t i = 0; i < kept - 1; i++)
    REQUIRE(fx.log[i].value == i);
  REQUIRE(fx.log[kept - 1].value == sent - 1);
  REQUIRE(fx.log[kept - 1].frame == 511);
  REQUIRE(fx.slices[0].latest == sent - 1);
  if constexpr(std::is_same_v<TestType, halp_port>)
    REQUIRE(fx.slices[0].dropped == int(sent - kept));

  // The next tick starts afresh
  r.send(7.f, 3);
  r.tick({{0, 512}});
  REQUIRE(allocations == 0);
  REQUIRE(fx.slices[1].count == 1);
  REQUIRE(fx.slices[1].dropped == 0);
  REQUIRE(fx.log.back().value == 7);
  REQUIRE(fx.log.back().frame == 3);
}

TEST_CASE("the messages beyond the capacity are not converted", "[ossia][timed]")
{
  rig<CountingReceiver> r;
  auto& fx = r.node->impl.effect;
  for(int i = 0; i < 5000; i++)
    r.send(float(i), i * 512 / 5000);
  fx.updates = 0;
  r.tick({{0, 512}});

  const int kept = fx.inputs.in.values.size();
  REQUIRE(kept < 5000);
  REQUIRE(fx.inputs.in.values.back().value == 4999);
  // One for each value kept, one for the latest, one for the port's own value
  REQUIRE(fx.updates <= kept + 2);
}

TEST_CASE("a note whose end is lost does not keep sounding", "[ossia][timed][midi]")
{
  rig<mtk::ArrayToMidi> r;
  const auto list = [](int a, int b, int c) {
    return std::vector<ossia::value>{a, b, c};
  };
  constexpr int controllers = 5000;
  r.send(list(0xB3, 64, 127), 0);
  r.send(list(0x93, 60, 100), 0);
  for(int i = 0; i < controllers; i++)
    r.send(list(0xB3, 1, i % 128), 1 + i * 500 / controllers);
  r.send(list(0x83, 60, 0), 505);
  r.send(list(0xB3, 64, 0), 506);
  // The latest list starts another note, which goes on
  r.send(list(0x93, 64, 100), 510);
  std::vector<bool> on(128);
  bool pedal = false;
  r.tick({{0, 512}}, [&] {
    auto& midi = *r.node->root_outputs()[0]->template target<ossia::midi_port>();
    libremidi::midi2_to_midi1 convert;
    for(const auto& ump : midi.messages)
      convert.convert(
          ump.data, ump.size(), ump.timestamp,
          [&](const unsigned char* m, std::size_t n, int64_t) {
        if(n == 3 && m[0] == 0x93)
          on[m[1]] = m[2] > 0;
        else if(n == 3 && m[0] == 0x83)
          on[m[1]] = false;
        else if(n == 3 && m[0] == 0xB3 && m[1] == 64)
          pedal = m[2] >= 64;
        // It does not end the notes that the pedal holds
        else if(n == 3 && m[0] == 0xB3 && m[1] == 123 && !pedal)
          on.assign(128, false);
        return stdx::error{};
      });
  });
  REQUIRE(r.node->impl.effect.inputs.bytes.dropped > 0);
  REQUIRE(!pedal);
  REQUIRE(!on[60]);
  REQUIRE(on[64]);
}

TEST_CASE("each message goes to one slice of the buffer", "[ossia][timed]")
{
  rig<Receiver<halp_port>> r;
  auto& fx = r.node->impl.effect;
  // Before the buffer, in each slice, at the boundary, after the buffer
  const std::vector<std::pair<float, int64_t>> sent{
      {1, -5}, {2, 0}, {3, 199}, {4, 200}, {5, 511}, {6, 512}, {7, 100000}};
  for(auto [value, timestamp] : sent)
    r.send(value, timestamp);
  r.tick({{0, 200}, {200, 312}});

  REQUIRE(fx.slices.size() == 2);
  REQUIRE(fx.slices[0].count == 3);
  REQUIRE(fx.slices[1].count == 4);
  CHECK(fx.slices[0].latest == 3.f);
  CHECK(fx.slices[1].latest == 7.f);
  REQUIRE(fx.slices[0].dropped == 0);
  REQUIRE(fx.slices[1].dropped == 0);
  const std::vector<int> frames{0, 0, 199, 0, 311, 311, 311};
  for(std::size_t i = 0; i < sent.size(); i++)
  {
    REQUIRE(fx.log[i].value == sent[i].first);
    REQUIRE(fx.log[i].frame == frames[i]);
  }
}

TEST_CASE("every channel's instance gets the messages once", "[ossia][timed]")
{
  // Inlet 0 is the audio, which has no cable here
  rig<MonoReceiver> r{1};
  for(int i = 0; i < 10; i++)
    r.send(float(i), i);
  r.tick({{0, 512}});

  int instances = 0;
  for(auto state : r.node->impl.full_state())
  {
    REQUIRE(state.effect.count == 10);
    instances++;
  }
  REQUIRE(instances == 2);
}
