#pragma once
#include <stdint.h>

namespace waveshare {

struct AccelG { float x, y, z; };

constexpr AccelG decode_panel_accel(const uint8_t (&data)[6]) {
  const auto axis = [&](int index) {
    const int i = 2 * index;
    return int16_t(uint16_t(data[i]) | uint16_t(data[i + 1]) << 8) / 16384.f;
  };
  // On this board X and Y already align with right and down on the touch side.
  return {axis(0), axis(1), axis(2)};
}

}  // namespace waveshare
