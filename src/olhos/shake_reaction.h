#pragma once
#include <stdint.h>

namespace display {

// Acceleration in g, with any consistent axis mapping. Opposite impulses are
// required to distinguish a shake from tilting the board or a single bump.
class ShakeReaction {
  struct Vector {
    float x = 0, y = 0, z = 0;
    constexpr float dot(Vector b) const { return x * b.x + y * b.y + z * b.z; }
  };
  Vector gravity, previous_pulse;
  uint32_t previous_sample = 0, first_pulse_at = 0, last_pulse_at = 0, started_at = 0;
  uint8_t pulses = 0;
  bool seeded = false, playing = false;

 public:
  static constexpr uint32_t duration_ms = 15000;

  constexpr bool active(uint32_t now) const { return playing && now - started_at < duration_ms; }
  constexpr uint32_t elapsed(uint32_t now) const { return now - started_at; }
  constexpr void reset_motion() { seeded = false; pulses = 0; }
  constexpr void cancel() { playing = false; reset_motion(); }

  constexpr bool sample(float x, float y, float z, uint32_t now) {
    if (active(now)) return false;
    // Clear playing after expiry, including when millis wraps back to started_at.
    playing = false;
    if (!seeded || now - previous_sample > 200) {
      gravity = {x, y, z};
      previous_sample = now;
      seeded = true;
      pulses = 0;
      return false;
    }
    previous_sample = now;
    const Vector impulse{x - gravity.x, y - gravity.y, z - gravity.z};
    gravity = {gravity.x + 0.22f * impulse.x, gravity.y + 0.22f * impulse.y, gravity.z + 0.22f * impulse.z};
    if (pulses && now - first_pulse_at > 1000) pulses = 0;
    const float strength = impulse.dot(impulse);
    if (strength < 0.95f * 0.95f) return false;
    if (!pulses) {
      first_pulse_at = now;
    } else {
      const float alignment = impulse.dot(previous_pulse);
      // A new pulse must be at least 120 degrees away in direction.
      if (now - last_pulse_at < 65 || alignment >= 0.f ||
          alignment * alignment < 0.25f * strength * previous_pulse.dot(previous_pulse)) return false;
    }
    previous_pulse = impulse;
    last_pulse_at = now;
    // Four strong alternating pulses over at least 350 ms, not a brief pickup jolt.
    if (++pulses < 4 || now - first_pulse_at < 350) return false;
    reset_motion();
    started_at = now;
    playing = true;
    return true;
  }
};

}  // namespace display
