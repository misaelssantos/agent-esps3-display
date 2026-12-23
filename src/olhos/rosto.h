// O que os rostos próprios têm em comum: o movimento e a cor de cada estado.
// Mesmas fórmulas de mood() em previews/agentes.html.
#pragma once
#include "agents.h"
#include "desenho.h"

static const Color C_CREAM = {255, 248, 220}, C_BLACK = {0, 0, 0};

struct Mood {
  display::State st;
  float t;                    // segundos no estado
  Color col;
  float p;                    // 0..1: derrubado (fora do ar)
  float happy, dx, dy;
  float lx, ly;               // olhar, -1..1
  float blink, pulse;
  bool bang;                  // "!" aceso
};

static Mood make_mood(display::State st, float t, Color brand) {
  using namespace display;
  Mood m = {};
  m.st = st; m.t = t; m.col = brand;
  const float b = fmodf(t + 1.2f, 3.7f);
  if ((st <= THINKING || st == CONFUSED) && b < 0.16f) m.blink = sinf(PI * b / 0.16f);
  switch (st) {
    case IDLE: {
      static const float LOOK[5][2] = {{0, 0}, {-1, -0.3f}, {-1, 0.4f}, {0.9f, -0.5f}, {0.3f, 0.3f}};
      const int i = (int)(t / 1.7f);
      const float k = smooth01(fmodf(t, 1.7f) / 0.22f);
      const float *from = LOOK[(i + 4) % 5], *to = LOOK[i % 5];
      m.lx = from[0] + (to[0] - from[0]) * k;
      m.ly = from[1] + (to[1] - from[1]) * k;
    } break;
    case WAITING: {
      const float q = fmodf(t, 2.8f);
      if (q < 0.45f) m.dy = -9.f * sinf(PI * q / 0.45f);
    } break;
    case THINKING: m.lx = fmodf(t, 4.4f) < 2.2f ? 0.8f : -0.7f; m.ly = -1; break;
    case HAPPY: m.happy = 1; m.dy = -fabsf(sinf(t * 5.5f)) * 14.f; break;
    case CONFUSED: {
      const float q = fmodf(t, 3.2f);
      m.dx = sinf(q * 38.f) * 10.f * expf(-q * 5.f);
      m.lx = -0.3f;
    } break;
    case ST_DOWN:
      m.p = smooth01((t - 0.35f) / 0.45f);
      m.col = t < 0.15f ? mixc(brand, C_WHITE, t / 0.15f) : mixc(C_WHITE, C_RED, smooth01((t - 0.15f) / 0.45f));
      if (t < 0.7f) m.dx = sinf(t * 55.f) * 14.f * expf(-t * 4.f);
      m.pulse = t > 0.7f ? 0.5f + 0.5f * sinf((t - 0.7f) * 2.f * PI * 1.1f) : 0.f;
      break;
    case ST_ERROR:
      m.col = C_AMBER;
      m.bang = (t > 0.12f && t < 0.5f) || (t >= 0.5f && ((int)(t * 4.f)) % 2 == 0);
      break;
    case ST_RECOVERED:
      m.p = 1.f - smooth01((t - 0.9f) / 0.45f);
      m.happy = smooth01((t - 1.15f) / 0.3f);
      m.col = mixc(C_RED, C_GREEN, smooth01((t - 0.8f) / 0.5f));
      if (t > 1.3f && t < 3.9f) m.dy = -fabsf(sinf((t - 1.3f) * 6.f)) * 13.f;
      break;
    default: break;
  }
  return m;
}

// Rosto girado em torno de (cx, cy).
struct Pose {
  float cx, cy, c, s;
  void set(float x, float y, float angle) { cx = x; cy = y; c = cosf(angle); s = sinf(angle); }
  void to_local(float x, float y, float &u, float &v) const {
    const float dx = x - cx, dy = y - cy;
    u = dx * c + dy * s; v = dy * c - dx * s;
  }
  void to_logical(float u, float v, float &x, float &y) const {
    x = cx + u * c - v * s; y = cy + u * s + v * c;
  }
};
