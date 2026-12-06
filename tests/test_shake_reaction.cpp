#include <cassert>
#include "../src/olhos/shake_reaction.h"

using display::ShakeReaction;

constexpr bool shake_triggers_once_for_fifteen_seconds() {
  ShakeReaction reaction;
  assert(!reaction.sample(0.f, 0.f, 1.f, 1000));
  assert(!reaction.sample(1.15f, 0.f, 1.f, 1050));
  assert(!reaction.sample(-1.2f, 0.f, 1.f, 1190));
  assert(!reaction.sample(1.2f, 0.f, 1.f, 1330));
  assert(reaction.sample(-1.2f, 0.f, 1.f, 1470));
  assert(reaction.active(1470));
  assert(!reaction.sample(-1.f, 0.f, 1.f, 2250));
  assert(!reaction.sample(1.f, 0.f, 1.f, 2350));
  assert(!reaction.sample(-1.f, 0.f, 1.f, 2450));
  assert(reaction.active(16469));
  return !reaction.active(16470);
}

constexpr bool picking_up_and_quick_jolts_do_not_trigger() {
  ShakeReaction reaction;
  assert(!reaction.sample(0.f, 0.f, 1.f, 1000));
  assert(!reaction.sample(0.75f, 0.f, 1.f, 1050));
  assert(!reaction.sample(-0.65f, 0.f, 1.f, 1170));
  assert(!reaction.sample(0.7f, 0.f, 1.f, 1290));
  assert(!reaction.sample(-0.65f, 0.f, 1.f, 1410));
  assert(!reaction.active(1410));
  reaction.reset_motion();
  assert(!reaction.sample(0.f, 0.f, 1.f, 2000));
  assert(!reaction.sample(1.2f, 0.f, 1.f, 2040));
  assert(!reaction.sample(-1.2f, 0.f, 1.f, 2110));
  assert(!reaction.sample(1.2f, 0.f, 1.f, 2180));
  assert(!reaction.sample(-1.2f, 0.f, 1.f, 2250));
  return !reaction.active(2250);
}

constexpr bool rejects_tilts_single_bumps_and_separated_impulses() {
  ShakeReaction reaction;
  // Slow quarter turn: gravity changes direction, but there is no rapid reversal.
  for (int i = 0; i <= 16; ++i)
    assert(!reaction.sample(i / 16.f, 0.f, (16 - i) / 16.f, 1000 + i * 45));
  reaction.reset_motion();
  assert(!reaction.sample(0.f, 0.f, 1.f, 3000));
  assert(!reaction.sample(0.f, 1.f, 1.f, 3050));
  assert(!reaction.sample(0.f, -0.9f, 1.f, 3150));
  for (uint32_t t = 3200; t <= 4050; t += 25)
    assert(!reaction.sample(0.f, 0.f, 1.f, t));
  assert(!reaction.sample(0.f, 1.f, 1.f, 4150));
  assert(!reaction.active(4200));
  return true;
}

constexpr bool lost_samples_do_not_complete_old_gesture() {
  ShakeReaction reaction;
  assert(!reaction.sample(0.f, 0.f, 1.f, 2000));
  assert(!reaction.sample(0.f, 0.f, 1.9f, 2100));
  assert(!reaction.sample(0.f, 0.f, 0.05f, 2200));
  assert(!reaction.sample(0.f, 0.f, 1.9f, 2500));
  return !reaction.active(2500);
}

constexpr bool shake_works_across_wrap_and_can_yield_to_alert() {
  ShakeReaction reaction;
  assert(!reaction.sample(0.f, 0.f, 1.f, 0xfffffeb0u));
  assert(!reaction.sample(0.f, 1.15f, 1.f, 0xfffffef0u));
  assert(!reaction.sample(0.f, -1.2f, 1.f, 0xffffff70u));
  assert(!reaction.sample(0.f, 1.2f, 1.f, 0xfffffff0u));
  assert(reaction.sample(0.f, -1.2f, 1.f, 112));
  assert(reaction.active(120));
  reaction.cancel();
  return !reaction.active(120) && !reaction.sample(0.f, -1.f, 1.f, 150);
}

static_assert(shake_triggers_once_for_fifteen_seconds(), "shake starts a single 15-second reaction");
static_assert(picking_up_and_quick_jolts_do_not_trigger(), "picking up the display or a brief jolt is not a shake");
static_assert(rejects_tilts_single_bumps_and_separated_impulses(), "normal movements must not start the reaction");
static_assert(lost_samples_do_not_complete_old_gesture(), "ignore partial gestures after sampling gaps");
static_assert(shake_works_across_wrap_and_can_yield_to_alert(), "shake remains interruptible across millis wrap");
