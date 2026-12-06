#include <cassert>
#include "../lib/waveshare_amoled/src/accel_sample.h"
#include "../src/olhos/display_settings.h"

constexpr bool reads_complete_words_from_captured_i2c_sample() {
  const uint8_t raw[] = {0xD0, 0x02, 0xB6, 0x36, 0xD0, 0xE3};
  const auto sample = waveshare::decode_panel_accel(raw);
  assert(sample.x == 0.0439453125f);
  assert(sample.y == 0.8548583984375f);
  assert(sample.z == -0.4404296875f);
  return true;
}

constexpr bool raw_gravity_rotates_the_screen_and_flat_preserves_angle() {
  // Acceleration pointing toward each edge in front-of-display coordinates.
  const uint8_t poses[][6] = {{0, 0, 0, 0xC0, 0, 0}, {0, 0x40, 0, 0, 0, 0},
                              {0, 0, 0, 0x40, 0, 0}, {0, 0xC0, 0, 0, 0, 0}};
  display::AutoRotate rotation;
  rotation.reset(3);
  uint32_t t = 1000;
  for (uint8_t turn = 0; turn < 4; ++turn) {
    const auto axis = waveshare::decode_panel_accel(poses[turn]);
    for (int i = 0; i < 5; ++i, t += 100) assert(rotation.sample(axis.x, axis.y, axis.z, t) == ((turn + 3) & 3));
    assert(rotation.sample(axis.x, axis.y, axis.z, t) == turn);
    t += 100;
  }
  const uint8_t upside_down_flat[] = {0, 0, 0, 0, 0, 0xC0};
  const auto flat = waveshare::decode_panel_accel(upside_down_flat);
  for (int i = 0; i < 7; ++i, t += 100) assert(rotation.sample(flat.x, flat.y, flat.z, t) == 3);
  return true;
}

static_assert(reads_complete_words_from_captured_i2c_sample(), "each axis uses its own signed 16-bit word");
static_assert(raw_gravity_rotates_the_screen_and_flat_preserves_angle(), "raw acceleration drives all four orientations");
