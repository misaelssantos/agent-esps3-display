// Formas básicas: tudo é desenhado em faixas, em coordenadas lógicas, por funções
// de distância (SDF). Incluído só por main.cpp.
#pragma once
#include <Arduino.h>
#include <math.h>
#include "board.h"
#include "display_settings.h"

#define N LCD_W

static uint8_t active_turn = 0;  // rotação da tela, em quartos de volta

// ---------------------------------------------------------------- coordenadas
// "lógico" = espaço onde o rosto é desenhado; "tela" = pixels do painel
static inline void screen_to_logical(int sx, int sy, int &lx, int &ly) {
  const auto p = display::to_logical({sx, sy}, active_turn, N);
  lx = p.x; ly = p.y;
}
static inline void logical_to_screen(int lx, int ly, int &sx, int &sy) {
  const auto p = display::to_screen({lx, ly}, active_turn, N);
  sx = p.x; sy = p.y;
}

// pixel RGB565 com bytes trocados; combina pelo máximo de cada canal
static inline void blend_max(uint16_t *p, float r, float g, float b) {
  uint16_t e = __builtin_bswap16(*p);
  int er = e >> 11, eg = (e >> 5) & 63, eb = e & 31;
  int nr = (int)(r * (31.f / 255.f) + 0.5f);
  int ng = (int)(g * (63.f / 255.f) + 0.5f);
  int nb = (int)(b * (31.f / 255.f) + 0.5f);
  nr = max(nr, er); ng = max(ng, eg); nb = max(nb, eb);
  *p = __builtin_bswap16((uint16_t)((min(nr, 31) << 11) | (min(ng, 63) << 5) | min(nb, 31)));
}

// ---------------------------------------------------------------- formas
struct Color { float r, g, b; };

static const Color C_RED = {255, 55, 55}, C_AMBER = {255, 165, 30}, C_GREEN = {70, 255, 150},
                   C_WHITE = {235, 245, 255}, C_SPARK = {255, 255, 200};
static inline float smooth01(float x) { x = constrain(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }
static inline Color mixc(Color a, Color b, float t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

struct EyeShape {
  float cx, cy, hw, hh, r;
  bool lid; float lid_y, slope, lid_norm;   // pálpebra superior (corte por reta)
  bool carve; float carve_cy, carve_r;      // olho "feliz": círculo recorta embaixo
};

struct BrowShape { float ax, ay, bx, by, th, alpha; };

static inline float eye_sdf(const EyeShape &e, float px, float py) {
  float qx = fabsf(px - e.cx) - e.hw + e.r, qy = fabsf(py - e.cy) - e.hh + e.r;
  float d;
  if (qx > 0.f || qy > 0.f) {  // perto de um canto: precisa da raiz
    float ox = fmaxf(qx, 0.f), oy = fmaxf(qy, 0.f);
    d = sqrtf(ox * ox + oy * oy) - e.r;
  } else {
    d = fmaxf(qx, qy) - e.r;
  }
  if (e.lid) d = fmaxf(d, (e.lid_y + (px - e.cx) * e.slope - py) * e.lid_norm);
  if (e.carve) {
    float dx = px - e.cx, dy = py - e.carve_cy;
    d = fmaxf(d, e.carve_r - sqrtf(dx * dx + dy * dy));
  }
  return d;
}

static inline float brow_sdf(const BrowShape &b, float px, float py) {
  float pax = px - b.ax, pay = py - b.ay, bax = b.bx - b.ax, bay = b.by - b.ay;
  float h = constrain((pax * bax + pay * bay) / (bax * bax + bay * bay), 0.f, 1.f);
  float dx = pax - bax * h, dy = pay - bay * h;
  return sqrtf(dx * dx + dy * dy) - b.th;
}

// mistura por cima do que já está no buffer (serve para cor escura sobre clara)
static inline void blend_over(uint16_t *p, float r, float g, float b, float cov) {
  uint16_t e = __builtin_bswap16(*p);
  int er = e >> 11, eg = (e >> 5) & 63, eb = e & 31;
  int nr = (int)(er + (r * (31.f / 255.f) - er) * cov + 0.5f);
  int ng = (int)(eg + (g * (63.f / 255.f) - eg) * cov + 0.5f);
  int nb = (int)(eb + (b * (31.f / 255.f) - eb) * cov + 0.5f);
  *p = __builtin_bswap16((uint16_t)((nr << 11) | (ng << 5) | nb));
}

// desenha uma forma (sdf em coordenadas lógicas) limitada ao retângulo lógico
// [lx0,lx1]x[ly0,ly1], apenas nas linhas da faixa atual.
// OVER: sobrescreve o fundo; senão, combina pelo máximo (só clareia).
template <bool OVER, typename F>
static void blit_sdf(uint16_t *buf, int y0, int rows, float lx0, float ly0, float lx1, float ly1,
                     Color c, float alpha, F sdf) {
  int ax, ay, bx, by;
  logical_to_screen((int)floorf(lx0) - 1, (int)floorf(ly0) - 1, ax, ay);
  logical_to_screen((int)ceilf(lx1) + 1, (int)ceilf(ly1) + 1, bx, by);
  int sx0 = max(min(ax, bx), 0), sx1 = min(max(ax, bx), N - 1);
  int sy0 = max(min(ay, by), y0), sy1 = min(max(ay, by), y0 + rows - 1);
  // pixel totalmente coberto e opaco: escreve direto (as formas quase não se sobrepõem)
  uint16_t solid = __builtin_bswap16((uint16_t)((((int)c.r >> 3) << 11) | (((int)c.g >> 2) << 5) | ((int)c.b >> 3)));
  bool opaque = alpha >= 0.999f;
  // A distância d diz quantos pixels dá para andar sem cruzar a borda: longe
  // dela pula o vazio ou pinta o miolo em bloco, e só calcula perto da borda.
  for (int sy = sy0; sy <= sy1; sy++) {
    uint16_t *row = buf + (sy - y0) * N;
    for (int sx = sx0; sx <= sx1;) {
      int lx, ly;
      screen_to_logical(sx, sy, lx, ly);
      float d = sdf(lx + 0.5f, ly + 0.5f);
      float cov = 0.5f - d;
      if (cov <= 0.f) {  // fora: próximos (d - 0.5) pixels também estão fora
        sx += max((int)(d - 0.5f), 1);
        continue;
      }
      if (cov >= 1.f && opaque) {  // dentro: próximos (-d - 0.5) pixels também
        int end = min(sx + max((int)(-d - 0.5f), 1), sx1 + 1);
        while (sx < end) row[sx++] = solid;
        continue;
      }
      cov = fminf(cov, 1.f) * alpha;
      if (OVER) blend_over(row + sx, c.r, c.g, c.b, cov);
      else blend_max(row + sx, c.r * cov, c.g * cov, c.b * cov);
      sx++;
    }
  }
}
template <typename F>
static void draw_sdf(uint16_t *buf, int y0, int rows, float lx0, float ly0, float lx1, float ly1,
                     Color c, float alpha, F sdf) {
  blit_sdf<false>(buf, y0, rows, lx0, ly0, lx1, ly1, c, alpha, sdf);
}
template <typename F>
static void paint_sdf(uint16_t *buf, int y0, int rows, float lx0, float ly0, float lx1, float ly1,
                      Color c, float alpha, F sdf) {
  blit_sdf<true>(buf, y0, rows, lx0, ly0, lx1, ly1, c, alpha, sdf);
}

// ---------------------------------------------------------------- polígonos
// Vértices lógicos; poly_ready() os leva para a tela, uma vez por quadro.
struct Poly { float x[96], y[96]; int n; float top, bottom; };

static void poly_ready(Poly &p) {
  // eixos lógicos vistos na tela, para girar com frações de pixel
  int ox, oy, xx, xy, yx, yy;
  logical_to_screen(0, 0, ox, oy);
  logical_to_screen(1, 0, xx, xy);
  logical_to_screen(0, 1, yx, yy);
  xx -= ox; xy -= oy; yx -= ox; yy -= oy;
  p.top = 1e9f; p.bottom = -1e9f;
  for (int i = 0; i < p.n; i++) {
    const float u = p.x[i] - 0.5f, v = p.y[i] - 0.5f;
    p.x[i] = ox + 0.5f + u * xx + v * yx;
    p.y[i] = oy + 0.5f + u * xy + v * yy;
    p.top = fminf(p.top, p.y[i]); p.bottom = fmaxf(p.bottom, p.y[i]);
  }
}

// Preenche um polígono já na tela por varredura (par-ímpar), sobrescrevendo o fundo:
// 4 sublinhas por linha e cobertura fracionária nas pontas suavizam as bordas.
static void fill_poly(uint16_t *buf, int y0, int rows, const Poly &p, Color c) {
  if (p.bottom < y0 || p.top > y0 + rows) return;
  struct { float top, bottom, x, slope; } edges[96];  // só as arestas que passam pela faixa
  int n_edges = 0;
  for (int i = 0, j = p.n - 1; i < p.n; j = i++) {
    const bool down = p.y[j] < p.y[i];
    const float top = down ? p.y[j] : p.y[i], bottom = down ? p.y[i] : p.y[j];
    if (bottom <= y0 || top >= y0 + rows || top == bottom) continue;
    const float slope = (p.x[i] - p.x[j]) / (p.y[i] - p.y[j]);
    edges[n_edges++] = {top, bottom, p.x[i] - p.y[i] * slope, slope};
  }
  // Por linha: edge[x] é a cobertura das pontas; step[x], a variação do miolo.
  // 256 = coberto. Os dois voltam a zero depois de pintar a linha.
  static int16_t scratch[portNUM_PROCESSORS][2][N + 2];  // um par por núcleo
  int16_t *const edge = scratch[xPortGetCoreID()][0], *const step = scratch[xPortGetCoreID()][1];
  const uint16_t solid = __builtin_bswap16((uint16_t)((((int)c.r >> 3) << 11) | (((int)c.g >> 2) << 5) | ((int)c.b >> 3)));
  const int first = max(y0, (int)floorf(p.top)), last = min(y0 + rows - 1, (int)ceilf(p.bottom));
  for (int y = first; y <= last; y++) {
    int left = N, right = -1;
    for (int k = 0; k < 4; k++) {
      const float sy = y + (k + 0.5f) / 4.f;
      float cross[32];
      int n = 0;
      for (int i = 0; i < n_edges && n < 32; i++) {
        if (sy < edges[i].top || sy >= edges[i].bottom) continue;
        const float x = edges[i].x + sy * edges[i].slope;
        int at = n++;  // insere em ordem
        while (at > 0 && cross[at - 1] > x) { cross[at] = cross[at - 1]; at--; }
        cross[at] = x;
      }
      for (int i = 0; i + 1 < n; i += 2) {
        const float a = constrain(cross[i], 0.f, (float)N), b = constrain(cross[i + 1], 0.f, (float)N);
        const int ia = (int)a, ib = (int)b;
        left = min(left, ia); right = max(right, ib);
        if (ia == ib) { edge[ia] += (int16_t)((b - a) * 64.f + 0.5f); continue; }
        edge[ia] += (int16_t)((ia + 1 - a) * 64.f + 0.5f);
        edge[ib] += (int16_t)((b - ib) * 64.f + 0.5f);
        step[ia + 1] += 64;
        step[ib] -= 64;
      }
    }
    uint16_t *row = buf + (y - y0) * N;
    int inside = 0;
    for (int x = left; x <= right; x++) {
      inside += step[x];
      const int cov = inside + edge[x];
      step[x] = edge[x] = 0;
      if (cov <= 0 || x >= N) continue;
      if (cov >= 256) row[x] = solid;
      else blend_over(row + x, c.r, c.g, c.b, cov / 256.f);
    }
  }
}

// retângulo de cantos redondos, em coordenadas lógicas
static void round_poly(Poly &out, float cx, float cy, float hw, float hh, float r) {
  out.n = 0;
  for (int corner = 0; corner < 4; corner++) {
    const float sx = corner == 0 || corner == 3 ? 1 : -1, sy = corner < 2 ? 1 : -1;
    for (int i = 0; i <= 5; i++) {
      const float a = (corner + i / 5.f) * PI / 2.f;
      out.x[out.n] = cx + sx * (hw - r) + cosf(a) * r;
      out.y[out.n] = cy + sy * (hh - r) + sinf(a) * r;
      out.n++;
    }
  }
}

// contorno de um caminho aberto (até 48 pontos) como um polígono só
static void outline_poly(Poly &out, const float *x, const float *y, int n, float half_width) {
  out.n = 2 * n;
  for (int i = 0; i < n; i++) {
    const int a = max(i - 1, 0), b = min(i + 1, n - 1);
    const float dx = x[b] - x[a], dy = y[b] - y[a], k = half_width / sqrtf(dx * dx + dy * dy);
    out.x[i] = x[i] - dy * k; out.y[i] = y[i] + dx * k;
    out.x[2 * n - 1 - i] = x[i] + dy * k; out.y[2 * n - 1 - i] = y[i] - dx * k;
  }
}

// Anel na borda redonda: cabeça brilhante girando com cauda que desvanece.
// Os pixels do anel (posição, ângulo, cobertura) são calculados uma vez no boot;
// a cada quadro só se compara o ângulo de cada pixel com o da cabeça.
static const float RING_R = 214.f, RING_T = 5.f, RING_TAIL = 2.4f;  // raio, meia espessura, cauda (rad)
static uint16_t *ring_x, *ring_ang;  // ângulo em 0..65535 = 0..2π
static uint8_t *ring_cov;
static int ring_row[N + 1];          // pixels da linha y: [ring_row[y], ring_row[y+1])

static void ring_init() {
  const float cx = N / 2.f, cy = N / 2.f;
  for (int pass = 0; pass < 2; pass++) {
    int n = 0;
    for (int y = 0; y < N; y++) {
      ring_row[y] = n;
      for (int x = 0; x < N; x++) {
        float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
        float cov = RING_T + 0.5f - fabsf(sqrtf(dx * dx + dy * dy) - RING_R);
        if (cov <= 0.f) continue;
        if (pass == 1) {
          ring_x[n] = x;
          ring_ang[n] = (uint16_t)((atan2f(dy, dx) + PI) * (65536.f / (2.f * PI)));
          ring_cov[n] = (uint8_t)(fminf(cov, 1.f) * 255.f);
        }
        n++;
      }
    }
    ring_row[N] = n;
    if (pass == 0) {
      ring_x = (uint16_t *)heap_caps_malloc(n * 2, MALLOC_CAP_INTERNAL);
      ring_ang = (uint16_t *)heap_caps_malloc(n * 2, MALLOC_CAP_INTERNAL);
      ring_cov = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_INTERNAL);
      assert(ring_x && ring_ang && ring_cov);
    }
  }
}

static void draw_ring(uint16_t *buf, int y0, int rows, float head, float alpha, Color c) {
  uint16_t head16 = (uint16_t)((head + PI) * (65536.f / (2.f * PI)));
  const float tail16 = RING_TAIL * (65536.f / (2.f * PI));
  for (int sy = y0; sy < y0 + rows; sy++) {
    uint16_t *row = buf + (sy - y0) * N;
    for (int i = ring_row[sy]; i < ring_row[sy + 1]; i++) {
      uint16_t diff = head16 - ring_ang[i];  // a volta de 2π sai de graça no uint16
      float a = diff < tail16 ? 1.f - diff / tail16 : 0.f;
      a = 0.10f + 0.90f * a * a;  // trilho fraco + cauda
      float cov = ring_cov[i] * (1.f / 255.f) * a * alpha;
      blend_max(row + ring_x[i], c.r * cov, c.g * cov, c.b * cov);
    }
  }
}

// anel cheio na borda, de 0 a sweep (0..1) em sentido horário a partir do topo
static void draw_ring_arc(uint16_t *buf, int y0, int rows, float sweep, float alpha, Color c) {
  uint32_t lim = sweep >= 0.999f ? 65536u : (uint32_t)(fmaxf(sweep, 0.f) * 65536.f);
  float a = alpha * (1.f / 255.f);
  for (int sy = y0; sy < y0 + rows; sy++) {
    uint16_t *row = buf + (sy - y0) * N;
    for (int i = ring_row[sy]; i < ring_row[sy + 1]; i++) {
      uint16_t prog = ring_ang[i] - 16384;  // 16384 = topo
      if (prog >= lim) continue;
      float cov = ring_cov[i] * a;
      blend_max(row + ring_x[i], c.r * cov, c.g * cov, c.b * cov);
    }
  }
}

// ---------------------------------------------------------------- texto
static void fill_rect(uint16_t *buf, int y0, int rows, int x, int y, int w, int h, uint16_t pixel) {
  int ax, ay, bx, by;
  logical_to_screen(x, y, ax, ay);
  logical_to_screen(x + w - 1, y + h - 1, bx, by);
  const int left = max(min(ax, bx), 0), right = min(max(ax, bx), N - 1);
  for (int sy = max(y0, min(ay, by)); sy <= min(y0 + rows - 1, max(ay, by)); sy++)
    for (int sx = left; sx <= right; sx++) buf[(sy - y0) * N + sx] = pixel;
}

// Fonte 5x7 clássica (ASCII 32..126): 5 colunas, bit 0 = linha de cima.
static const uint8_t FONT[95][5] = {
  {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
  {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
  {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x08,0x2A,0x1C,0x2A,0x08},{0x08,0x08,0x3E,0x08,0x08},
  {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
  {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
  {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
  {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
  {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
  {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
  {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x01,0x01},{0x3E,0x41,0x41,0x51,0x32},
  {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
  {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x04,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
  {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
  {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x7F,0x20,0x18,0x20,0x7F},
  {0x63,0x14,0x08,0x14,0x63},{0x03,0x04,0x78,0x04,0x03},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
  {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
  {0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
  {0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x08,0x14,0x54,0x54,0x3C},
  {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x00,0x7F,0x10,0x28,0x44},
  {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
  {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
  {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
  {0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
  {0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x10,0x08,0x08,0x10,0x08},
};

// uma linha de texto centrada em cx, topo em top, pixels da fonte ampliados S vezes;
// corta o que passar de maxw pixels
static void draw_text(uint16_t *buf, int y0, int rows, const char *s, float cx, float top, int S,
                      float maxw, Color c, float alpha) {
  const int cw = 6 * S;
  int n = min((int)strlen(s), (int)(maxw / cw));
  if (n <= 0) return;
  const int x0 = (int)roundf(cx - (n * cw - S) / 2.f), y_top = (int)roundf(top);
  uint16_t pixel = 0;
  blend_max(&pixel, c.r * alpha, c.g * alpha, c.b * alpha);
  for (int i = 0; i < n; i++) {
    uint8_t ch = (uint8_t)s[i];
    if (ch < 32 || ch > 126) ch = '?';
    for (int col = 0; col < 5; col++) {
      const uint8_t bits = FONT[ch - 32][col];
      for (int from = 0; from < 7;) {  // cada trecho vertical aceso é um retângulo
        if (!(bits >> from & 1)) { from++; continue; }
        int to = from;
        while (to < 7 && (bits >> to & 1)) to++;
        fill_rect(buf, y0, rows, x0 + i * cw + col * S, y_top + from * S, S, (to - from) * S, pixel);
        from = to;
      }
    }
  }
}

// ícone de Wi-Fi: ponto + 3 arcos de 90° abertos para cima, cada um com sua opacidade
static void draw_wifi(uint16_t *buf, int y0, int rows, float px, float py, float sc, const float a[4],
                      Color c) {
  float rd = 6.f * sc;
  if (a[0] > 0.01f)
    draw_sdf(buf, y0, rows, px - rd, py - rd, px + rd, py + rd, c, a[0], [&](float x, float y) {
      float dx = x - px, dy = y - py;
      return sqrtf(dx * dx + dy * dy) - rd;
    });
  for (int k = 0; k < 3; k++) {
    if (a[k + 1] < 0.01f) continue;
    float R = (18.f + 13.f * k) * sc, t = 3.6f * sc;
    draw_sdf(buf, y0, rows, px - R - t, py - R - t, px + R + t, py + 2, c, a[k + 1], [&](float x, float y) {
      float dx = x - px, dy = y - py;
      float ring = fabsf(sqrtf(dx * dx + dy * dy) - R) - t;
      float wedge = (fabsf(dx) + dy) * 0.7071f;  // < 0 dentro do cone de 90° para cima
      return fmaxf(ring, wedge);
    });
  }
}
