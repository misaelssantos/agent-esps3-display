#pragma once

#include <stdint.h>

namespace display {

enum class Rotation : uint8_t { Deg0, Deg90, Deg180, Deg270, Auto };
enum class ClockStyle : uint8_t { Digital, Analog, Hybrid };
constexpr int min_brightness = 1, max_brightness = 100;
constexpr int min_idle = 1, max_idle = 3600;

constexpr const char *clock_style_id(ClockStyle style) {
  switch (style) {
    case ClockStyle::Analog: return "analogico";
    case ClockStyle::Hybrid: return "hibrido";
    default: return "digital";
  }
}

constexpr ClockStyle next_clock_style(ClockStyle style) {
  return style == ClockStyle::Hybrid ? ClockStyle::Digital : ClockStyle(int(style) + 1);
}

struct Settings {
  int brightness = 100;
  bool clock = false;
  int idle_seconds = 60;
  Rotation rotation = Rotation::Deg0;
  ClockStyle clock_style = ClockStyle::Digital;
  bool default_face = false;  // robot eyes for every agent, ignoring its harness

  constexpr bool operator==(const Settings &b) const {
    return brightness == b.brightness && clock == b.clock &&
           idle_seconds == b.idle_seconds && rotation == b.rotation && clock_style == b.clock_style &&
           default_face == b.default_face;
  }
};

constexpr int rotation_degrees(Rotation r) { return static_cast<int>(r) * 90; }
constexpr bool in_range(int n, int lo, int hi) { return n >= lo && n <= hi; }

// Bit 24 extends the clock style and bit 25 is default_face. Older records leave them clear.
constexpr uint32_t pack(const Settings &s) {
  return s.brightness | (uint32_t(s.clock) << 7) |
         (uint32_t(s.idle_seconds) << 8) | (uint32_t(s.rotation) << 20) |
         (uint32_t(s.clock_style) << 23) | (uint32_t(s.default_face) << 25);
}

constexpr Settings unpack(uint32_t word) {
  const Settings s{int(word & 127), bool(word & 128), int((word >> 8) & 4095), Rotation((word >> 20) & 7),
                   ClockStyle((word >> 23) & 3), bool((word >> 25) & 1)};
  return !(word >> 26) && in_range(s.brightness, min_brightness, max_brightness) &&
         in_range(s.idle_seconds, min_idle, max_idle) && s.rotation <= Rotation::Auto &&
         s.clock_style <= ClockStyle::Hybrid ? s : Settings{};
}

// This endpoint accepts a bounded, flat object with ASCII keys and scalar values.
// Parse the whole object before touching the output (including when it aliases base).
constexpr bool parse_settings(const char *p, const Settings &base, Settings &out) {
  Settings next = base;
  unsigned seen = 0;
  auto space = [&] { while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p; };
  auto take = [&](char c) { space(); if (*p != c) return false; ++p; return true; };
  auto match = [&](const char *s) {
    space();
    const char *q = p;
    while (*s && *q == *s) { ++q; ++s; }
    if (*s) return false;
    p = q;
    return true;
  };
  auto number = [&]() {
    space();
    if (*p < '0' || *p > '9') return -1;
    if (*p == '0') { ++p; return 0; }
    int n = 0;
    while (*p >= '0' && *p <= '9') {
      n = n * 10 + *p++ - '0';
      if (n > max_idle) return -1;
    }
    return n;
  };
  if (!take('{')) return false;
  do {
    unsigned field = 0;
    if (match("\"brilho\"")) field = 1;
    else if (match("\"relogio\"")) field = 2;
    else if (match("\"inatividade_segundos\"")) field = 4;
    else if (match("\"rotacao\"")) field = 8;
    else if (match("\"estilo_relogio\"")) field = 16;
    else if (match("\"animacao\"")) field = 32;
    else return false;
    if ((seen & field) || !take(':')) return false;
    seen |= field;
    if (field == 1) {
      next.brightness = number();
      if (!in_range(next.brightness, min_brightness, max_brightness)) return false;
    } else if (field == 2) {
      if (match("true")) next.clock = true;
      else if (match("false")) next.clock = false;
      else return false;
    } else if (field == 4) {
      next.idle_seconds = number();
      if (!in_range(next.idle_seconds, min_idle, max_idle)) return false;
    } else if (field == 16) {
      if (match("\"digital\"")) next.clock_style = ClockStyle::Digital;
      else if (match("\"analogico\"")) next.clock_style = ClockStyle::Analog;
      else if (match("\"hibrido\"")) next.clock_style = ClockStyle::Hybrid;
      else return false;
    } else if (field == 32) {
      if (match("\"padrao\"")) next.default_face = true;
      else if (match("\"por_agente\"")) next.default_face = false;
      else return false;
    } else if (match("\"auto\"")) {
      next.rotation = Rotation::Auto;
    } else {
      const int angle = number();
      if (!in_range(angle, 0, 270) || angle % 90) return false;
      next.rotation = Rotation(angle / 90);
    }
  } while (take(','));
  if (!take('}')) return false;
  space();
  if (*p) return false;
  out = next;
  return true;
}

struct Point { int x, y; };

constexpr Point to_screen(Point p, uint8_t turn, int size) {
  const int m = size - 1;
  switch (turn) {
    case 1: return {m - p.y, p.x};
    case 2: return {m - p.x, m - p.y};
    case 3: return {p.y, m - p.x};
    default: return p;
  }
}
constexpr Point to_logical(Point p, uint8_t turn, int size) {
  return to_screen(p, (4 - turn) & 3, size);
}
constexpr int magnitude(int x) { return x < 0 ? -x : x; }
constexpr bool is_panel_swipe(Point from, Point to, int size) {
  const int dy = to.y - from.y;
  return from.y <= size / 4 && dy >= size / 6 && dy > magnitude(to.x - from.x) * 2;
}

// Carga aproximada de uma célula LiPo pela tensão (mV); -1 = sem bateria.
constexpr int battery_percent(int mv) {
  constexpr int curve[][2] = {{3300, 0},  {3600, 5},  {3700, 15}, {3750, 30}, {3800, 45},
                              {3900, 65}, {4000, 80}, {4100, 92}, {4150, 100}};
  if (mv < 2500) return -1;
  if (mv <= curve[0][0]) return 0;
  for (int i = 1; i < 9; ++i)
    if (mv <= curve[i][0])
      return curve[i - 1][1] + (mv - curve[i - 1][0]) * (curve[i][1] - curve[i - 1][1]) /
                                   (curve[i][0] - curve[i - 1][0]);
  return 100;
}

enum class SettingsPage : uint8_t { Brightness, Clock, Rotation, Battery };

class SettingsPanel {
  bool opened = false;
  SettingsPage current = SettingsPage::Brightness;
  uint32_t last_touch = 0;

 public:
  constexpr bool is_open() const { return opened; }
  constexpr SettingsPage page() const { return current; }
  constexpr void open(uint32_t now) { opened = true; current = SettingsPage::Brightness; last_touch = now; }
  constexpr void close() { opened = false; }
  constexpr void interact(uint32_t now) { if (opened) last_touch = now; }

  constexpr bool swipe(Point from, Point to) {
    const int dx = to.x - from.x, dy = to.y - from.y;
    if (!opened || magnitude(dx) < 60 || 2 * magnitude(dx) <= 3 * magnitude(dy)) return false;
    const int next = int(current) + (dx < 0 ? 1 : -1);
    if (next < int(SettingsPage::Brightness) || next > int(SettingsPage::Battery)) return false;
    current = static_cast<SettingsPage>(next);
    return true;
  }

  constexpr bool expire(uint32_t now) {
    if (!opened || now - last_touch < 15000u) return false;
    close();
    return true;
  }
};

constexpr bool clock_due(const Settings &s, uint32_t activity, uint32_t now, bool blocked, bool synced) {
  return s.clock && !blocked && synced && now - activity >= uint32_t(s.idle_seconds) * 1000;
}

class AutoRotate {
  uint8_t turn = 0, candidate = 0;
  uint32_t since = 0, previous = 0;

 public:
  constexpr void reset(uint8_t angle) { turn = candidate = angle; since = previous = 0; }

  // Accelerometer readings in g, with x right and y down in panel coordinates.
  // Acceleration at rest points UP, so the logical top follows the dominant axis.
  constexpr uint8_t sample(float x, float y, float z, uint32_t ms) {
    const float xx = x * x, yy = y * y, norm2 = xx + yy + z * z;
    const float abs_x = x < 0 ? -x : x, abs_y = y < 0 ? -y : y;
    const float delta = abs_x > abs_y ? abs_x - abs_y : abs_y - abs_x;
    uint8_t proposal = turn;
    if (norm2 >= 0.64f && norm2 <= 1.56f && (xx >= 0.25f || yy >= 0.25f) && delta > 0.18f) {
      proposal = abs_x > abs_y ? (x > 0 ? 1 : 3) : (y > 0 ? 2 : 0);
    }
    if (proposal != candidate || ms - previous > 350) {
      candidate = proposal;
      since = ms;
    }
    previous = ms;
    if (ms - since >= 500) turn = candidate;
    return turn;
  }
};

}  // namespace display
