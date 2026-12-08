/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <avnd/common/aggregates.hpp>
#include <avnd/common/struct_reflection.hpp>

#include <cstdio>
#include <type_traits>

namespace
{
int g_failures = 0;
#define CHECK(cond)                                               \
  do                                                              \
  {                                                               \
    if(!(cond))                                                   \
    {                                                             \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      ++g_failures;                                               \
    }                                                             \
  } while(0)

struct Port
{
  int value{};
};
struct Other
{
  float v{};
};

struct Group
{
  enum
  {
    recursive_group
  };
  Port a, b, c;
};

struct NestedGroup
{
  enum
  {
    recursive_group
  };
  Port head;
  Group inner;
  Other tone;
};

struct Mixed
{
  Port lead;
  Group fx;
  Other knob;
  NestedGroup bank;
  Port tail;
};

struct Wide
{
  Group g0, g1, g2, g3, g4, g5, g6, g7, g8, g9, g10, g11, g12, g13, g14, g15;
  Group g16, g17, g18, g19, g20, g21, g22, g23, g24, g25, g26, g27, g28, g29, g30, g31;
};

template <typename T>
using FI = avnd::fields_introspection<T>;

template <typename T>
void number_leaves(T& obj)
{
  int i = 0;
  FI<T>::for_all(obj, [&](auto& field) {
    if constexpr(requires { field.value; })
      field.value = ++i;
    else
      field.v = ++i;
  });
}

static_assert(FI<Mixed>::size == 1 + 3 + 1 + 5 + 1);
static_assert(FI<Wide>::size == 32 * 3);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<0, Mixed>, Port>);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<4, Mixed>, Other>);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<6, Mixed>, Port>);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<9, Mixed>, Other>);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<10, Mixed>, Port>);

void mixed()
{
  Mixed m{};
  number_leaves(m);
  CHECK(m.lead.value == 1);
  CHECK(m.fx.a.value == 2);
  CHECK(m.fx.c.value == 4);
  CHECK(m.knob.v == 5);
  CHECK(m.bank.head.value == 6);
  CHECK(m.bank.inner.a.value == 7);
  CHECK(m.bank.inner.c.value == 9);
  CHECK(m.bank.tone.v == 10);
  CHECK(m.tail.value == 11);

  CHECK(&avnd::pfr::get<6>(m) == &m.bank.inner.a);
  CHECK(&avnd::pfr::get<10>(m) == &m.tail);
}

void wide()
{
  Wide w{};
  number_leaves(w);
  CHECK(w.g0.a.value == 1);
  CHECK(w.g15.c.value == 48);
  CHECK(w.g16.a.value == 49);
  CHECK(w.g31.c.value == 96);
  CHECK(&avnd::pfr::get<95>(w) == &w.g31.c);
}

#if !AVND_USE_BOOST_PFR
struct EmptyGroup
{
  enum
  {
    recursive_group
  };
};

struct ArrayGroup
{
  enum
  {
    recursive_group
  };
  Port head;
  Group inner;
  Other tones[2];
};

struct Arrays
{
  Port lead;
  EmptyGroup nothing;
  Other knobs[3];
  ArrayGroup banks[2];
  Port tail;
};

static_assert(FI<Arrays>::size == 1 + 0 + 3 + 2 * 6 + 1);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<1, Arrays>, Other>);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<4, Arrays>, Port>);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<8, Arrays>, Other>);
static_assert(std::is_same_v<avnd::pfr::tuple_element_t<16, Arrays>, Port>);

void arrays()
{
  Arrays m{};
  number_leaves(m);
  CHECK(m.lead.value == 1);
  CHECK(m.knobs[0].v == 2);
  CHECK(m.knobs[2].v == 4);
  CHECK(m.banks[0].head.value == 5);
  CHECK(m.banks[0].inner.a.value == 6);
  CHECK(m.banks[0].inner.c.value == 8);
  CHECK(m.banks[0].tones[0].v == 9);
  CHECK(m.banks[0].tones[1].v == 10);
  CHECK(m.banks[1].head.value == 11);
  CHECK(m.banks[1].tones[1].v == 16);
  CHECK(m.tail.value == 17);

  CHECK(&avnd::pfr::get<5>(m) == &m.banks[0].inner.a);
  CHECK(&avnd::pfr::get<16>(m) == &m.tail);
}
#else
void arrays() { }
#endif
}

int main()
{
  mixed();
  wide();
  arrays();
  if(g_failures == 0)
    std::puts("test_flat_tie: ok");
  return g_failures == 0 ? 0 : 1;
}
