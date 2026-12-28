/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "../examples/Advanced/Audio/BeatJuggler.hpp"
#include "../examples/Advanced/Audio/HalfTime.hpp"

#include <Dataflow/EffectLanesRig.hpp>

#include <avnd/binding/ossia/data_node.hpp>
#include <avnd/binding/ossia/mono_audio_node.hpp>
#include <avnd/binding/ossia/ossia_audio_node.hpp>

namespace
{
// Replace the fixture's gain with a real processor between the feed and mix.
// Output cut keeps recording while the pattern is off. Start, not Gate, is
// what distinguishes an adjacent hit from a tie.
template <typename T>
void play(audio_rig& r, int trigger, int until)
{
  auto fx = std::make_shared<oscr::safe_node<T>>(r.frames, 48000., 1);
  r.add(fx);
  fx->finish_init();
  fx->audio_configuration_changed({&r.e});
  auto& s = r.chain.lanes[0].signals[audio_port::which];
  s.in_node = s.out_node = fx;
  s.in = fx->root_inputs()[0];
  s.out = fx->root_outputs()[0];
  r.lanes[0]->cut = lane_cut::output;
  r.listen(0, lane_event::start, fx, fx->root_inputs()[trigger]);
  r.reconnect();
  r.start();
  while(r.date < until)
  {
    {
      request_gate gate{r.lanes[0]->gate};
      fx->request(r.token());
    }
    r.tick();
  }
}
}

TEST_CASE("Half Time follows hits and ties inside a sequencer lane", "[ossia][rhythm]")
{
  const int block = GENERATE(64, 512, 4096);
  audio_rig r{{pattern({steps("112-")})}, 1, false, block};
  play<ao::HalfTime>(r, 4, 6300);
  for(int c = 0; c < 2; ++c)
  {
    const auto& out = r.heard[c];
    // The sixteenth is 1500 frames. Check after the 96-frame lane ramps.
    CHECK(out[200] == audio_rig::signal(100, c));
    CHECK(out[1700] == audio_rig::signal(1600, c));
    CHECK(out[3200] == audio_rig::signal(2350, c));
    CHECK(out[4700] == audio_rig::signal(4700, c));
    CHECK(out[6200] == audio_rig::signal(6100, c));
  }
}

TEST_CASE("Beat Juggler can recall the preceding off steps", "[ossia][rhythm]")
{
  audio_rig r{{pattern({steps("----1---")}, 8)}, 1};
  play<ao::BeatJuggler>(r, 5, 8000);
  for(int c = 0; c < 2; ++c)
  {
    CHECK(r.heard[c][5800] == audio_rig::signal(5800, c));
    CHECK(r.heard[c][6200] == audio_rig::signal(200, c));
    CHECK(r.heard[c][7700] == audio_rig::signal(7700, c));
  }
}
