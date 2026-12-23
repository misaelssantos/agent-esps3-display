// Garota dos fones, a personagem do ícone do Hermes Agent. O cabelo é o próprio
// preto da tela, com contorno claro; os fones têm a cor do estado.
#pragma once
#include "rosto.h"

static const Color C_GOLD = {255, 215, 0}, C_HONEY = {255, 191, 0}, C_BRONZE = {205, 127, 50};

struct HermesLine { BrowShape b; Color c; };
struct HermesEye { float x, y, rx, ry; };
static struct {
  Mood m;
  Pose pose;
  Color line, led;
  Poly hair, band, face, fringe, shine;  // já na tela
  Poly cups[6];                    // por fone: borda preta, concha, furo
  Poly bars[8];                    // som, em "processando"
  HermesLine lines[48];            // traços por cima do rosto
  int n_lines;
  HermesEye eyes[2];
  bool open_eyes;
} hermes;

// ---------------------------------------------------------------- moldes (espaço da cabeça)
static Poly hermes_hair, hermes_band, hermes_face;
static const Poly HERMES_FRINGE = {
  {-82, -82, -68, -62, -46, -36, -18, -4, 14, 30, 46, 62, 68, 82, 82},
  {-60, 34, 8, -14, -4, -16, -6, -18, -6, -16, -4, -14, 8, 34, -60}, 15};
static const Poly HERMES_SHINE = {
  {-84, -66, -56, -44, -32, -20, -8, 6, 18, 32, 46, 60, 82, 60, 46, 32, 18, 6, -8, -20, -32, -44, -56, -66},
  {-54, -78, -52, -82, -54, -84, -60, -85, -56, -82, -56, -76, -54, -64, -46, -66, -44, -68, -48, -68, -43, -66,
   -42, -62}, 24};

static void hermes_point(Poly &p, float x, float y) { p.x[p.n] = x; p.y[p.n] = y; p.n++; }
static void hermes_curve(Poly &p, float ax, float ay, float bx, float by, float x, float y) {  // Bézier cúbica
  const float x0 = p.x[p.n - 1], y0 = p.y[p.n - 1];
  for (int i = 1; i <= 8; i++) {
    const float t = i / 8.f, u = 1.f - t;
    hermes_point(p, u * u * u * x0 + 3 * u * u * t * ax + 3 * u * t * t * bx + t * t * t * x,
                 u * u * u * y0 + 3 * u * u * t * ay + 3 * u * t * t * by + t * t * t * y);
  }
}
static void hermes_molds() {
  // o alto da cabeça não precisa de contorno: é onde passa o arco dos fones
  static Poly h, arc;
  hermes_point(h, 120, -6);
  hermes_curve(h, 121, 50, 106, 78, 140, 102);
  hermes_curve(h, 112, 126, 72, 116, 62, 84);
  hermes_point(h, -62, 84);
  hermes_curve(h, -72, 116, -112, 126, -140, 102);
  hermes_curve(h, -106, 78, -121, 50, -120, -6);
  outline_poly(hermes_hair, h.x, h.y, h.n, 2.5f);
  for (int i = 0; i <= 32; i++) {
    const float a = -PI + 0.12f + (PI - 0.24f) * i / 32.f;
    hermes_point(arc, cosf(a) * 124, sinf(a) * 124 - 2);
  }
  outline_poly(hermes_band, arc.x, arc.y, arc.n, 4);
  Poly &f = hermes_face;
  hermes_point(f, -76, -40);
  hermes_point(f, -76, 22);
  hermes_curve(f, -72, 70, -30, 98, 0, 110);
  hermes_curve(f, 30, 98, 72, 70, 76, 22);
  hermes_point(f, 76, -40);
}

static void hermes_place(Poly &out, const Poly &mold) {
  out.n = mold.n;
  for (int i = 0; i < mold.n; i++) hermes.pose.to_logical(mold.x[i], mold.y[i], out.x[i], out.y[i]);
  poly_ready(out);
}
static void hermes_line(float ax, float ay, float bx, float by, float th, Color c = C_BLACK) {
  if (hermes.n_lines == 48) return;
  HermesLine &l = hermes.lines[hermes.n_lines++];
  hermes.pose.to_logical(ax, ay, l.b.ax, l.b.ay);
  hermes.pose.to_logical(bx, by, l.b.bx, l.b.by);
  l.b.th = th; l.b.alpha = 1; l.c = c;
}
static void hermes_arc(float cx, float cy, float r, float from, float to, float th) {
  for (int i = 0; i < 6; i++) {
    const float a = from + (to - from) * i / 6.f, b = from + (to - from) * (i + 1) / 6.f;
    hermes_line(cx + cosf(a) * r, cy + sinf(a) * r, cx + cosf(b) * r, cy + sinf(b) * r, th);
  }
}
static void hermes_bend(float ax, float ay, float mx, float my, float bx, float by, float th) {  // Bézier quadrática
  float x = ax, y = ay;
  for (int i = 1; i <= 4; i++) {
    const float t = i / 4.f, u = 1.f - t;
    const float nx = u * u * ax + 2 * u * t * mx + t * t * bx, ny = u * u * ay + 2 * u * t * my + t * t * by;
    hermes_line(x, y, nx, ny, th);
    x = nx; y = ny;
  }
}

static void hermes_prepare(const Mood &m) {
  using namespace display;
  if (!hermes_hair.n) hermes_molds();
  const float t = m.t;
  const bool alert = m.st == ST_DOWN || m.st == ST_ERROR || m.st == ST_RECOVERED;
  float rot = 0;
  switch (m.st) {
    case IDLE: rot = 0.025f * sinf(t * 1.2f); break;
    case WAITING: rot = 0.09f; break;
    case THINKING: rot = 0.05f * sinf(t * 5.f); break;
    case HAPPY: rot = 0.09f * sinf(t * 5.5f); break;
    case CONFUSED: rot = -0.11f + 0.02f * sinf(t * 3.f); break;
    case ST_ERROR: break;
    default: rot = 0.13f * m.p; break;
  }
  hermes.m = m;
  hermes.pose.set(N / 2.f + m.dx, 205.f + m.dy * 0.8f + 8.f * m.p, rot);
  hermes.line = alert ? mixc(C_CREAM, m.col, 0.35f) : C_CREAM;
  hermes.led = alert ? m.col : C_GOLD;
  hermes_place(hermes.hair, hermes_hair);
  hermes_place(hermes.band, hermes_band);
  hermes_place(hermes.face, hermes_face);
  hermes_place(hermes.fringe, HERMES_FRINGE);
  hermes_place(hermes.shine, HERMES_SHINE);

  static const float CUP[3][3] = {{19, 35, 15}, {15, 31, 13}, {5, 17, 5}};
  static Poly mold;
  for (int i = 0; i < 6; i++) {
    const float *c = CUP[i % 3];
    round_poly(mold, i < 3 ? -122 : 122, 3, c[0], c[1], c[2]);
    hermes_place(hermes.cups[i], mold);
  }
  if (m.st == THINKING) for (int i = 0; i < 8; i++) {
    const float s = i < 4 ? -1 : 1;
    const int k = i % 4;
    const float h = (8 + 20 * fabsf(sinf(t * (5 + k) + k * 1.7f + s))) * (1 - k * 0.17f);
    round_poly(hermes.bars[i], N / 2.f + s * (152 + k * 11), 206, 3, h + 3, 3);
    poly_ready(hermes.bars[i]);
  }

  hermes.n_lines = 0;
  const bool smile = m.happy > 0.5f;
  hermes.open_eyes = m.p <= 0.5f && !smile;
  for (int i = 0; i < 2; i++) {
    const float s = i ? 1 : -1, x = s * 36;
    if (m.p > 0.5f) {
      hermes_line(x - 13, 13, x + 13, 39, 3.5f);
      hermes_line(x + 13, 13, x - 13, 39, 3.5f);
    } else if (smile) {
      hermes_arc(x, 34, 17, -PI + 0.25f, -0.25f, 3);
      for (int j = 0; j < 3; j++)  // bochechas
        hermes_line(s * 56 + j * 6 - 6, 50, s * 56 + j * 6 - 9, 57, 1.6f, {230, 120, 110});
    } else {
      const float k = m.st == CONFUSED ? (i ? 0.75f : 1.15f) : m.st == WAITING ? 1.12f : 1.f;
      float h = 21.f * k * (1.f - 0.9f * m.blink);
      if (m.st == THINKING || m.st == ST_ERROR) h *= 0.62f;
      hermes.eyes[i] = {x + m.lx * 5, 26 + m.ly * 4, 14 * k, h};
      hermes_bend(x - s * 17, 25 - h, x, 20 - h, x + s * 21, 33 - h, 3);  // cílios
    }
    if (m.st == ST_ERROR) hermes_line(s * 20, 8, s * 52, -7, 3);
    if (m.st == THINKING) hermes_line(s * 20, 4, s * 52, -1, 3);
  }
  if (smile || m.p > 0.5f || m.st == WAITING) return;  // boca aberta: hermes_mouth()
  if (m.st == CONFUSED) {
    hermes_bend(-14, 76, -7, 68, 0, 75, 2.25f);
    hermes_bend(0, 75, 7, 82, 14, 73, 2.25f);
  } else if (m.st == ST_ERROR) {
    hermes_arc(0, 86, 12, -PI + 0.4f, -0.4f, 2.25f);
  } else {
    hermes_line(-8, 75, 8, 75, 2.25f);
  }
}

// ---------------------------------------------------------------- desenho
static inline float hermes_len(float x, float y) { return sqrtf(x * x + y * y); }
// pinta uma SDF escrita no espaço da cabeça, contida no retângulo de centro (u, v)
template <typename F>
static void hermes_paint(uint16_t *buf, int y0, int rows, float u, float v, float hw, float hh, Color c, float alpha,
                         F sdf) {
  float x, y;
  const Pose &p = hermes.pose;
  p.to_logical(u, v, x, y);
  const float rx = hw * fabsf(p.c) + hh * fabsf(p.s), ry = hw * fabsf(p.s) + hh * fabsf(p.c);
  paint_sdf(buf, y0, rows, x - rx, y - ry, x + rx, y + ry, c, alpha, [&](float px, float py) {
    float lu, lv;
    p.to_local(px, py, lu, lv);
    return sdf(lu, lv);
  });
}
static void hermes_ellipse(uint16_t *buf, int y0, int rows, float u, float v, float rx, float ry, Color c) {
  const float small = fminf(rx, ry);  // nunca passa da distância real: o salto de pixels continua seguro
  const float ix = 1.f / rx, iy = 1.f / ry;
  hermes_paint(buf, y0, rows, u, v, rx, ry, c, 1.f,
               [=](float x, float y) { return (hermes_len((x - u) * ix, (y - v) * iy) - 1.f) * small; });
}
static void hermes_mouth(uint16_t *buf, int y0, int rows) {
  const Mood &m = hermes.m;
  if (m.happy > 0.5f) {  // sorriso: meio disco vermelho com borda
    auto half = [&](float grow, Color c) {
      hermes_paint(buf, y0, rows, 0, 72, 16, 10, c, 1.f,
                   [=](float x, float y) { return fmaxf(hermes_len(x, y - 66) - 13 - grow, 67.3f - grow - y); });
    };
    half(2.25f, C_BLACK);
    half(-2.25f, {190, 60, 60});
  } else if (m.p > 0.5f) {
    hermes_ellipse(buf, y0, rows, 0, 76, 9, 7, C_BLACK);
  } else if (m.st == display::WAITING) {
    hermes_ellipse(buf, y0, rows, 0, 74, 6, 5 + 2 * sinf(m.t * 3.f), C_BLACK);
  }
}

static void hermes_extras(uint16_t *buf, int y0, int rows) {
  using namespace display;
  const Mood &m = hermes.m;
  const float C = N / 2.f, t = m.t;
  auto segment = [&](const BrowShape &b, Color c, float alpha) {
    draw_sdf(buf, y0, rows, fminf(b.ax, b.bx) - b.th, fminf(b.ay, b.by) - b.th, fmaxf(b.ax, b.bx) + b.th,
             fmaxf(b.ay, b.by) + b.th, c, alpha, [&](float x, float y) { return brow_sdf(b, x, y); });
  };
  switch (m.st) {
    case WAITING:  // ondas saindo dos fones
      for (int i = 0; i < 4; i++) {
        const float s = i < 2 ? -1 : 1, q = fmodf(t * 0.8f + (i % 2) * 0.5f, 1.f), R = 26 + q * 34, cx = C + s * 128;
        const float x0 = s > 0 ? cx : cx - R - 3, x1 = s > 0 ? cx + R + 3 : cx;
        draw_sdf(buf, y0, rows, x0, 205 - R * 0.6f - 4, x1, 205 + R * 0.6f + 4, C_GOLD, 1.f - q, [=](float x, float y) {
          const float dx = (x - cx) * s, dy = fabsf(y - 205);
          return fmaxf(fabsf(hermes_len(dx, dy) - R) - 2.5f, dy * 0.825f - dx * 0.565f);  // abertura de 0,6 rad
        });
      }
      break;
    case THINKING:  // barras de som
      for (int i = 0; i < 8; i++) fill_poly(buf, y0, rows, hermes.bars[i], i % 2 ? C_BRONZE : C_HONEY);
      break;
    case HAPPY: {  // brilhos
      static const int16_t SPOTS[6][2] = {{-175, -85}, {-95, -160}, {110, -155}, {178, -60}, {-178, 60}, {172, 85}};
      for (int i = 0; i < 6; i++) {
        const float q = t + 2 - i * 0.12f, R = 16 * (0.75f + 0.35f * sinf(q * 4 + i)), th = R * 0.18f + 0.5f;
        const float x = C + SPOTS[i][0], y = C + SPOTS[i][1], a = cosf(q * 2) * R, b = sinf(q * 2) * R;
        segment({x - a, y - b, x + a, y + b, th, 1}, C_GOLD, 1.f);
        segment({x + b, y - a, x - b, y + a, th, 1}, C_GOLD, 1.f);
      }
    } break;
    case CONFUSED:
      draw_text(buf, y0, rows, "?", C + 150, 72 + 6 * sinf(t * 2.5f), 8, N, C_GOLD, 1.f);
      break;
    case ST_ERROR:
      if (m.bang) for (int i = 0; i < 2; i++) {
        const float x = C + (i ? 172 : -172);
        segment({x, 173, x, 205, 7, 1}, m.col, 1.f);
        segment({x, 227, x + 0.1f, 227, 8, 1}, m.col, 1.f);
      }
      break;
    default: break;
  }
}

static void hermes_draw(uint16_t *buf, int y0, int rows) {
  const Mood &m = hermes.m;
  fill_poly(buf, y0, rows, hermes.hair, hermes.line);
  fill_poly(buf, y0, rows, hermes.face, hermes.line);
  fill_poly(buf, y0, rows, hermes.fringe, C_BLACK);
  fill_poly(buf, y0, rows, hermes.shine, hermes.line);

  fill_poly(buf, y0, rows, hermes.band, hermes.led);
  const Color shell = m.st == display::ST_DOWN ? mixc(C_BLACK, hermes.led, 0.35f + 0.65f * m.pulse) : hermes.led;
  for (int i = 0; i < 6; i++) fill_poly(buf, y0, rows, hermes.cups[i], i % 3 == 1 ? shell : C_BLACK);
  if (hermes.open_eyes) for (const HermesEye &e : hermes.eyes) {
    hermes_ellipse(buf, y0, rows, e.x, e.y, e.rx, e.ry, C_BLACK);
    if (e.ry <= 8) continue;
    const float k = e.rx / 14;
    hermes_ellipse(buf, y0, rows, e.x - 4, e.y - e.ry * 0.38f, 5 * k, 5 * k, C_WHITE);
    hermes_ellipse(buf, y0, rows, e.x + 5, e.y + e.ry * 0.4f, 2.5f * k, 2.5f * k, C_WHITE);
  }
  hermes_mouth(buf, y0, rows);
  for (int i = 0; i < hermes.n_lines; i++) {
    const BrowShape &b = hermes.lines[i].b;
    paint_sdf(buf, y0, rows, fminf(b.ax, b.bx) - b.th, fminf(b.ay, b.by) - b.th, fmaxf(b.ax, b.bx) + b.th,
              fmaxf(b.ay, b.by) + b.th, hermes.lines[i].c, 1.f, [&](float x, float y) { return brow_sdf(b, x, y); });
  }
  hermes_extras(buf, y0, rows);
}
