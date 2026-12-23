// Clawd, o mascote em pixels do Claude Code: célula de 16 x 36 px.
#pragma once
#include "rosto.h"

struct ClawdBox { float x, y, hw, hh; };  // centro e meias medidas, no espaço do corpo
static struct {
  Mood m;
  Pose pose;
  ClawdBox body[7], eyes[2];
  BrowShape marks[4];   // olhos em traço (X, feliz, apertado)
  bool strokes;
  float reach_x, reach_y;
} clawd;

static inline float clawd_box_sdf(const ClawdBox &b, float u, float v) {
  return fmaxf(fabsf(u - b.x) - b.hw, fabsf(v - b.y) - b.hh);
}
static inline ClawdBox clawd_rect(float x, float y, float w, float h) {
  return {x + w / 2, y + h / 2, w / 2, h / 2};
}
static inline float clawd_snap(float v) { return roundf(v / 4.f) * 4.f; }  // movimento em degraus de pixel

static void clawd_prepare(const Mood &m) {
  using namespace display;
  const float U = 16.f, t = m.t;
  float x = clawd_snap(m.dx), y = clawd_snap(m.dy), squash = 0, arm_l = 0, arm_r = 0, rot = 0;
  float leg[4] = {0, 0, 0, 0};
  switch (m.st) {
    case IDLE: squash = sinf(t * 2.f) > 0 ? 4 : 0; break;
    case WAITING: arm_r = -1.f - ((int)(t * 5.f) % 2) * 0.6f; break;  // acenando
    case THINKING: {                                                  // correndo
      const bool step = (int)(t * 9.f) % 2;
      for (int i = 0; i < 4; i++) leg[i] = (i % 2 == 0) == step ? -12 : 0;
      arm_l = step ? -0.35f : 0.2f; arm_r = step ? 0.2f : -0.35f;
      y = step ? -4 : 0;
    } break;
    case HAPPY:
      arm_l = arm_r = -1.4f;
      y = clawd_snap(m.dy * 2.4f);
      if (y < -8) for (float &l : leg) l = -8;
      break;
    case CONFUSED: rot = 0.1f * sinf(t * 1.8f) - 0.06f; arm_l = -0.7f; break;
    case ST_ERROR: arm_l = arm_r = -1; y = ((int)(t * 14.f) % 2) * 4; break;
    case ST_DOWN: for (int i = 0; i < 4; i++) leg[i] = -4.f - 4.f * sinf(t * 2.f + i); break;
    default: break;
  }
  if (m.p > 0) rot = PI * m.p;  // capota de pernas para o ar
  clawd.m = m;
  clawd.pose.set(N / 2.f + x, 218.f + y + 18.f * m.p, rot);

  clawd.body[0] = clawd_rect(-6 * U, -72 + squash, 12 * U, 144 - squash);
  clawd.body[1] = clawd_rect(-8 * U, arm_l * 36, 2 * U + 1, 34);
  clawd.body[2] = clawd_rect(6 * U - 1, arm_r * 36, 2 * U + 1, 34);
  static const int8_t LEG_X[4] = {-5, -3, 2, 4};
  for (int i = 0; i < 4; i++) clawd.body[3 + i] = clawd_rect(LEG_X[i] * U, 71, U, 36 + leg[i]);
  // retângulo que contém o corpo girado
  const float c = fabsf(clawd.pose.c), s = fabsf(clawd.pose.s), rx = 8 * U, ry = 108;
  clawd.reach_x = rx * c + ry * s; clawd.reach_y = rx * s + ry * c;

  const float lx = clawd_snap(m.lx * 14), ly = clawd_snap(m.ly * 10);
  clawd.strokes = m.p > 0.5f || m.happy > 0.5f || m.st == ST_ERROR;
  for (int i = 0; i < 2; i++) {
    const float side = i ? 1 : -1, ex = side * 3.5f * U + lx, ey = -18 + ly + squash;
    float w = U, h = 36.f * (1.f - 0.88f * m.blink);
    if (m.st == WAITING) h *= 1.2f;
    if (m.st == THINKING) h *= 0.6f;
    if (m.st == CONFUSED) { h *= i ? 0.55f : 1.25f; w = i ? 16 : 20; }
    clawd.eyes[i] = {ex, ey, w / 2, h / 2};
    float a[2][4];  // dois traços por olho
    if (m.p > 0.5f) {
      const float k[2][4] = {{ex - 15, ey - 15, ex + 15, ey + 15}, {ex + 15, ey - 15, ex - 15, ey + 15}};
      memcpy(a, k, sizeof(a));
    } else if (m.st == ST_ERROR) {
      const float k[2][4] = {{ex + side * 17, ey - 14, ex - side * 13, ey + 1},
                             {ex - side * 13, ey + 1, ex + side * 17, ey + 16}};
      memcpy(a, k, sizeof(a));
    } else {
      const float k[2][4] = {{ex - 17, ey + 11, ex, ey - 8}, {ex, ey - 8, ex + 17, ey + 11}};
      memcpy(a, k, sizeof(a));
    }
    for (int j = 0; j < 2; j++) {
      BrowShape &b = clawd.marks[i * 2 + j];
      clawd.pose.to_logical(a[j][0], a[j][1], b.ax, b.ay);
      clawd.pose.to_logical(a[j][2], a[j][3], b.bx, b.by);
      b.th = 5; b.alpha = 1;
    }
  }
}

static void clawd_rect_fill(uint16_t *buf, int y0, int rows, float x, float y, float w, float h, Color c,
                            float alpha = 1.f) {
  const ClawdBox b = clawd_rect(x, y, w, h);
  paint_sdf(buf, y0, rows, x, y, x + w, y + h, c, alpha, [&](float px, float py) { return clawd_box_sdf(b, px, py); });
}

static void clawd_extras(uint16_t *buf, int y0, int rows) {
  using namespace display;
  const Mood &m = clawd.m;
  const float C = N / 2.f, t = m.t;
  switch (m.st) {
    case WAITING: {  // balão com três pontos
      const EyeShape balloon = {C, 86, 52, 24, 8};
      paint_sdf(buf, y0, rows, C - 52, 62, C + 52, 110, C_CREAM, 1.f,
                [&](float x, float y) { return eye_sdf(balloon, x, y); });
      clawd_rect_fill(buf, y0, rows, C + 16, 108, 16, 14, C_CREAM);
      for (int i = 0; i < 3; i++)
        clawd_rect_fill(buf, y0, rows, C - 34 + i * 28, 80, 12, 12, C_BLACK, (int)(t * 3.f) % 4 > i ? 1.f : 0.2f);
    } break;
    case THINKING: {  // faísca pulsando em cima e o chão passando embaixo
      static const float PULSE[6] = {0.3f, 0.6f, 0.85f, 1, 0.8f, 0.5f};
      static const float RAY[8] = {1, 0.8f, 0.94f, 0.74f, 1, 0.84f, 0.9f, 0.76f};
      const float R = 34.f * PULSE[(int)(t * 7.f) % 6];
      for (int i = 0; i < 8; i++) {
        const float a = t + i * PI / 4, L = R * RAY[i];
        const BrowShape ray = {C, 84, C + cosf(a) * L, 84 + sinf(a) * L, fmaxf(R * 0.075f, 1.2f), 1};
        draw_sdf(buf, y0, rows, fminf(ray.ax, ray.bx) - 4, fminf(ray.ay, ray.by) - 4, fmaxf(ray.ax, ray.bx) + 4,
                 fmaxf(ray.ay, ray.by) + 4, C_CREAM, 1.f, [&](float x, float y) { return brow_sdf(ray, x, y); });
      }
      for (int i = 0; i < 4; i++)
        clawd_rect_fill(buf, y0, rows, 370 - fmodf(t * 150 + i * 70, 280), 331, 26, 5, m.col, 0.45f);
    } break;
    case HAPPY: {  // corações subindo
      static const uint8_t HEART[5] = {0b01010, 0b11111, 0b11111, 0b01110, 0b00100};
      static const int16_t HEART_X[4] = {-150, 128, -104, 162};
      for (int i = 0; i < 4; i++) {
        const float w = fmodf(t * 0.55f + i * 0.25f, 1.f);
        const float hx = C + HEART_X[i] - 12, hy = clawd_snap(190 - w * 90);
        draw_sdf(buf, y0, rows, hx, hy, hx + 30, hy + 30, i % 2 ? C_CREAM : m.col, 1.f - w, [=](float x, float y) {
          const int col = (int)floorf((x - hx) / 6), row = (int)floorf((y - hy) / 6);
          return col >= 0 && col < 5 && row >= 0 && row < 5 && (HEART[row] >> (4 - col) & 1) ? -1.f : 1.f;
        });
      }
    } break;
    case CONFUSED:
      draw_text(buf, y0, rows, "?", C + 112, 68 + clawd_snap(6 * sinf(t * 2.5f)), 9, N, C_CREAM, 1.f);
      break;
    case ST_ERROR:
      if (m.bang) draw_text(buf, y0, rows, "!", C, 62, 9, N, m.col, 1.f);
      break;
    default: break;
  }
}

static void clawd_draw(uint16_t *buf, int y0, int rows) {
  const Pose &p = clawd.pose;
  draw_sdf(buf, y0, rows, p.cx - clawd.reach_x, p.cy - clawd.reach_y, p.cx + clawd.reach_x, p.cy + clawd.reach_y,
           clawd.m.col, 1.f, [&](float x, float y) {
    float u, v, d = 1e9f;
    p.to_local(x, y, u, v);
    for (const ClawdBox &b : clawd.body) d = fminf(d, clawd_box_sdf(b, u, v));
    return d;
  });
  if (clawd.strokes) {
    for (const BrowShape &b : clawd.marks)
      paint_sdf(buf, y0, rows, fminf(b.ax, b.bx) - b.th, fminf(b.ay, b.by) - b.th, fmaxf(b.ax, b.bx) + b.th,
                fmaxf(b.ay, b.by) + b.th, C_BLACK, 1.f, [&](float x, float y) { return brow_sdf(b, x, y); });
  } else {
    for (const ClawdBox &e : clawd.eyes) {
      float ex, ey;
      p.to_logical(e.x, e.y, ex, ey);
      const float reach = e.hw + e.hh;
      paint_sdf(buf, y0, rows, ex - reach, ey - reach, ex + reach, ey + reach, C_BLACK, 1.f, [&](float x, float y) {
        float u, v;
        p.to_local(x, y, u, v);
        return clawd_box_sdf(e, u, v);
      });
    }
  }
  clawd_extras(buf, y0, rows);
}
