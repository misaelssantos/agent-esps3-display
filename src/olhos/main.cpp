// Olhos de robô: protótipo das animações de estado de um agente de IA.
//
// Estados do agente: ocioso, aguardando, processando, feliz, confuso.
// Monitoração: fora_do_ar (fica), erro (~3 s e volta ao anterior), recuperado
// (~4 s e vai para ocioso); aceitam o nome do alvo, mostrado embaixo dos olhos.
// - Rede (se wifi_secrets.h existir): http://olhos.local, ver rede.cpp
// - Sem Wi-Fi configurado: passa sozinho pelos estados a cada 7 s
// - Toque na tela: pula para o próximo estado
// - Serial (115200): nome do estado (ou 1..8), opcionalmente seguido do alvo,
//   e Enter; "auto" liga/desliga a troca automática
//
// Desenho: a tela é renderizada em faixas de STRIP linhas em buffers na RAM
// interna (2 buffers: enquanto um vai por DMA, o outro é desenhado). As formas
// são funções de distância (SDF), o que dá bordas suavizadas de graça.

#include <Arduino.h>
#include <math.h>
#include "board.h"
#include "jpeg_decoder.h"
#include "rede.h"

#define ROTATION 0  // 0, 90, 180 ou 270: gire se o rosto ficar de lado
#define STRIP 24    // linhas por faixa (par)
#define N LCD_W
#define AUTO_MS 7000

static Board board;
static SemaphoreHandle_t free_bufs;
static uint16_t *bufs[2];

static bool IRAM_ATTR on_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *) {
  BaseType_t w = pdFALSE;
  xSemaphoreGiveFromISR(free_bufs, &w);
  return w == pdTRUE;
}

// ---------------------------------------------------------------- coordenadas
// "lógico" = espaço onde o rosto é desenhado; "tela" = pixels do painel
static inline void screen_to_logical(int sx, int sy, int &lx, int &ly) {
#if ROTATION == 90
  lx = sy; ly = N - 1 - sx;
#elif ROTATION == 180
  lx = N - 1 - sx; ly = N - 1 - sy;
#elif ROTATION == 270
  lx = N - 1 - sy; ly = sx;
#else
  lx = sx; ly = sy;
#endif
}
static inline void logical_to_screen(int lx, int ly, int &sx, int &sy) {
#if ROTATION == 90
  sx = N - 1 - ly; sy = lx;
#elif ROTATION == 180
  sx = N - 1 - lx; sy = N - 1 - ly;
#elif ROTATION == 270
  sx = ly; sy = N - 1 - lx;
#else
  sx = lx; sy = ly;
#endif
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

// desenha uma forma (sdf em coordenadas lógicas) limitada ao retângulo lógico
// [lx0,lx1]x[ly0,ly1], apenas nas linhas da faixa atual
template <typename F>
static void draw_sdf(uint16_t *buf, int y0, int rows, float lx0, float ly0, float lx1, float ly1,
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
      blend_max(row + sx, c.r * cov, c.g * cov, c.b * cov);
      sx++;
    }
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

// ---------------------------------------------------------------- texto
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
  float x0 = roundf(cx - (n * cw - S) / 2.f);
  draw_sdf(buf, y0, rows, x0, top, x0 + n * cw, top + 7 * S, c, alpha, [&](float x, float y) {
    int px = (int)floorf(x - x0), py = (int)floorf(y - top);
    if (px < 0 || py < 0 || px >= n * cw || py >= 7 * S) return 2.f;
    int col = (px % cw) / S;
    if (col >= 5) return 1.f;
    uint8_t ch = (uint8_t)s[px / cw];
    if (ch < 32 || ch > 126) ch = '?';
    return (FONT[ch - 32][col] >> (py / S)) & 1 ? -1.f : 1.f;
  });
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

// ---------------------------------------------------------------- estados
enum State { IDLE, WAITING, THINKING, HAPPY, CONFUSED, ST_DOWN, ST_ERROR, ST_RECOVERED, NSTATES };
static const char *STATE_NAMES[NSTATES] = {"ocioso", "aguardando", "processando", "feliz", "confuso",
                                           "fora_do_ar", "erro", "recuperado"};
// nomes de eventos de monitoração aceitos no lugar do estado
static const struct { const char *event; State state; } EVENT_ALIASES[] = {
  {"monitoring.target.down", ST_DOWN},
  {"monitoring.errors.new", ST_ERROR},
  {"monitoring.target.recovered", ST_RECOVERED},
};
static const float ERROR_SECS = 3.3f, RECOVERED_SECS = 4.2f;  // estados passageiros

static const Color C_RED = {255, 55, 55}, C_AMBER = {255, 165, 30}, C_GREEN = {70, 255, 150},
                   C_WHITE = {235, 245, 255}, C_SPARK = {255, 255, 200};
static inline float smooth01(float x) { x = constrain(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }
static inline Color mixc(Color a, Color b, float t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

// tudo float para poder interpolar campo a campo
struct Face {
  float w, h, r;             // tamanho do olho
  float lid, slant;          // pálpebra (0..1 da altura) e inclinação (rad, + = canto interno desce)
  float happy;               // 0..1 olho em arco
  float brow;                // opacidade das sobrancelhas
  float liftL, liftR;        // altura extra das sobrancelhas
  float angL, angR;          // inclinação (rad, + = ponta interna sobe)
  float scaleL, scaleR;      // escala de cada olho
  float tilt;                // inclinação da cabeça (px de desnível entre olhos)
  float cr, cg, cb;          // cor
  float ring;                // opacidade do anel de processamento
  float xm;                  // 0..1 olhos viram X (fora do ar)
};
static_assert(sizeof(Face) % sizeof(float) == 0, "Face deve conter só floats");

static Face target_for(State s) {
  Face f = {110, 150, 38, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 190, 255, 0};
  switch (s) {
    case IDLE: break;
    case WAITING:  // sobrancelhas erguidas, olhos maiores, cabeça inclinada
      f.w = 118; f.h = 168; f.r = 42;
      f.brow = 1; f.liftL = f.liftR = 22; f.angL = f.angR = 0.12f;
      f.tilt = 10; f.cr = 40; f.cg = 225; f.cb = 255;
      break;
    case THINKING:  // semicerrados, concentrados, anel girando
      f.w = 112; f.lid = 0.38f; f.slant = 0.15f;
      f.brow = 1; f.liftL = f.liftR = 2; f.angL = f.angR = -0.15f;
      f.cr = 110; f.cg = 120; f.cb = 255; f.ring = 1;
      break;
    case HAPPY:  // olhos em arco
      f.w = 118; f.r = 50; f.happy = 1;
      f.cr = 70; f.cg = 255; f.cb = 150;
      break;
    case CONFUSED:  // olhos desiguais, uma sobrancelha sobe e outra desce
      f.scaleL = 1.15f; f.scaleR = 0.82f;
      f.brow = 1; f.liftL = 24; f.liftR = 0; f.angL = 0.25f; f.angR = -0.25f;
      f.tilt = -6; f.cr = 255; f.cg = 150; f.cb = 60;
      break;
    case ST_DOWN:  // olhos viram X vermelho (a sequência fica em build_shapes)
      f.xm = 1; f.cr = C_RED.r; f.cg = C_RED.g; f.cb = C_RED.b;
      break;
    case ST_ERROR:  // franzidos, sobrancelhas em V, âmbar
      f.w = 118; f.h = 140; f.lid = 0.30f; f.slant = 0.34f;
      f.brow = 1; f.liftL = f.liftR = 4; f.angL = f.angR = -0.32f;
      f.cr = C_AMBER.r; f.cg = C_AMBER.g; f.cb = C_AMBER.b;
      break;
    case ST_RECOVERED:  // de X para olhos felizes (cor e tempo em build_shapes)
      f.w = 118; f.r = 50; f.happy = 1;
      f.cr = C_GREEN.r; f.cg = C_GREEN.g; f.cb = C_GREEN.b;
      break;
    default: break;
  }
  return f;
}

static State state = IDLE;
static float state_t = 0;
static Face cur;
static float look_x = 0, look_y = 0, look_tx = 0, look_ty = 0, next_look = 1;
static float blink_in = 3, blink_ph = -1;
static bool double_blink = false;
static float ring_head = 0;
static bool auto_cycle = true;
static uint32_t last_change = 0;
static uint32_t state_serial = 0;  // conta trocas de estado (para saber se alguém mexeu)

// painel de rede: ícone de Wi-Fi no alto e log embaixo dos olhos
static RedeStatus net_st = REDE_DESLIGADA;
static float net_t = 0;       // segundos desde a última mudança de status
static float net_ui = 0;      // opacidade do painel
static bool celebrating = false;
static State before_celebrate = IDLE;
static uint32_t celebrate_serial = 0;

// imagem enviada pela rede: fica na tela até img_until ou até outra ação
static uint16_t *img_fb;  // N x N, RGB565 com bytes trocados, na PSRAM
static bool img_active = false, img_drawn = false;
static uint32_t img_until = 0;

// nome do alvo (monitoração) mostrado embaixo dos olhos; só ASCII, a fonte não tem acentos
static char alvo[41] = "";
// "erro" é passageiro: guarda para onde voltar
static State error_return = IDLE;
static char error_return_alvo[41] = "";

static void set_alvo(char *dst, const char *src) {
  // UTF-8 -> ASCII: letras acentuadas (U+00C0..U+00FF) viram a letra sem acento
  static const char LATIN1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  int n = 0;
  for (const uint8_t *p = (const uint8_t *)src; *p && n < 40; p++) {
    uint8_t ch = *p;
    if (ch == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) { dst[n++] = LATIN1[*++p - 0x80]; continue; }
    if (ch >= 0x80) {  // outro caractere multibyte: pula os bytes de continuação
      while ((p[1] & 0xC0) == 0x80) p++;
      dst[n++] = '?';
      continue;
    }
    dst[n++] = ch < 32 ? ' ' : (char)ch;
  }
  dst[n] = 0;
}

static void set_state(State s, const char *alvo_new = "") {
  if (s == ST_ERROR && state != ST_ERROR) {  // lembra o estado (e o alvo) de antes do alerta
    error_return = state == ST_RECOVERED ? IDLE : state;
    strcpy(error_return_alvo, alvo);
  }
  img_active = false;
  state_serial++;
  state = s;
  state_t = 0;
  last_change = millis();
  set_alvo(alvo, alvo_new);
  if (alvo[0]) Serial.printf("estado: %s (%s)\n", STATE_NAMES[s], alvo);
  else Serial.printf("estado: %s\n", STATE_NAMES[s]);
}

static float frand(float a, float b) { return a + (b - a) * (esp_random() / 4294967295.f); }

static void update(float dt) {
  state_t += dt;
  // estados passageiros voltam sozinhos
  if (state == ST_ERROR && state_t > ERROR_SECS) {
    char a[41];
    strcpy(a, error_return_alvo);
    set_state(error_return, a);
  } else if (state == ST_RECOVERED && state_t > RECOVERED_SECS) {
    set_state(IDLE);
  }

  Face tgt = target_for(state);
  float k = 1.f - expf(-dt * 9.f);
  float *c = (float *)&cur, *t = (float *)&tgt;
  for (size_t i = 0; i < sizeof(Face) / sizeof(float); i++) c[i] += (t[i] - c[i]) * k;

  switch (state) {
    case IDLE:  // olhar passeando
      if (net_st == REDE_CONECTANDO || net_st == REDE_CAIU) {  // procurando a rede
        look_tx = sinf(state_t * 1.4f) * 46.f; look_ty = -10;
        break;
      }
      next_look -= dt;
      if (next_look <= 0) {
        look_tx = frand(-40, 40); look_ty = frand(-22, 22);
        next_look = frand(1.2f, 3.0f);
      }
      break;
    case WAITING: look_tx = 0; look_ty = 4; break;  // olhando para você
    case THINKING: {                                  // olha para cima, alternando o lado
      bool a = fmodf(state_t, 4.4f) < 2.2f;
      look_tx = a ? 34 : -30; look_ty = -30;
    } break;
    case HAPPY: look_tx = 0; look_ty = 0; break;
    case CONFUSED: look_tx = -12; look_ty = -6; break;
    case ST_ERROR: look_tx = 0; look_ty = 6; break;
    default: look_tx = 0; look_ty = 0; break;
  }
  float kl = 1.f - expf(-dt * 12.f);  // movimento rápido, tipo sacada
  look_x += (look_tx - look_x) * kl;
  look_y += (look_ty - look_y) * kl;

  // piscar (fora dos estados com animação própria)
  if (blink_ph < 0 && state <= CONFUSED && state != HAPPY) {
    blink_in -= dt;
    if (blink_in <= 0) {
      blink_ph = 0;
      double_blink = frand(0, 1) < 0.2f;
      blink_in = frand(2.5f, 6.0f);
    }
  }
  if (blink_ph >= 0) {
    blink_ph += dt / 0.16f;
    if (blink_ph >= 1) {
      blink_ph = -1;
      if (double_blink) { double_blink = false; blink_in = 0.12f; }
    }
  }

  ring_head = fmodf(ring_head + dt * 4.5f, 2.f * PI);
}

// ---------------------------------------------------------------- render
static EyeShape eyes[2];
static BrowShape brows[2];

// extras das animações de monitoração (preenchidos em build_shapes, usados em render)
static BrowShape xarms[4];  // X dos olhos: 2 traços por olho
static Color draw_col;
static Color fx_ring_col, fx_text_col;
static float fx_ring_alpha, fx_ring_sweep, fx_arrow, fx_arrow_y, fx_bang, fx_spark_t, fx_text_alpha;
static bool fx_glitch;

static void build_shapes() {
  float blink = blink_ph >= 0 ? sinf(PI * blink_ph) : 0.f;
  float x_off = 0, y_off = 0, brow_pop = 0;
  Face f = cur;  // cópia: as animações de monitoração mexem por cima
  Color col = {f.cr, f.cg, f.cb};
  float p = f.xm;  // 0..1 olho -> X
  const float t = state_t;
  fx_ring_alpha = 0; fx_ring_sweep = 1; fx_arrow = 0; fx_bang = 0; fx_spark_t = -1;
  fx_text_alpha = 1; fx_glitch = false;
  switch (state) {
    case ST_DOWN: {  // susto (arregala, treme, clarão branco), vira X vermelho e cai; alarme pulsando
      float surprise = t < 0.35f ? smooth01(t / 0.15f) : 1.f - smooth01((t - 0.35f) / 0.3f);
      p = fminf(f.xm, smooth01((t - 0.35f) / 0.45f));
      if (t < 0.7f) x_off = sinf(t * 55.f) * 16.f * expf(-t * 4.f);
      if (t > 1.2f) x_off += sinf((t - 1.2f) * 1.6f) * 4.f;
      f.w += 18.f * surprise; f.h += 30.f * surprise;
      float flash = t < 0.15f ? t / 0.15f : 1.f - smooth01((t - 0.15f) / 0.45f);
      col = mixc(col, C_WHITE, flash);
      float pulse = t > 0.7f ? 0.5f + 0.5f * sinf((t - 0.7f) * 2.f * PI * 1.1f) : 0.f;
      fx_ring_col = C_RED;
      fx_ring_alpha = t > 0.7f ? 0.2f + 0.75f * pulse : 0.f;
      fx_arrow = t > 0.8f ? 0.3f + 0.7f * pulse : 0.f;
      fx_arrow_y = 6.f * pulse;
      fx_text_col = C_RED;
      fx_text_alpha = smooth01((t - 0.6f) / 0.3f);
    } break;
    case ST_ERROR:  // glitch, olhos franzidos e "!" piscando
      fx_glitch = t < 0.55f || (t > 1.9f && t < 2.0f);
      fx_bang = ((t > 0.12f && t < 0.5f) || (t >= 0.5f && ((int)(t * 4.f)) % 2 == 0)) ? 1.f : 0.f;
      fx_ring_col = C_AMBER;
      fx_ring_alpha = t < 0.7f ? 1.f - t / 0.7f : 0.f;
      fx_text_col = C_AMBER;
      break;
    case ST_RECOVERED:  // X vermelho -> anel verde se fecha -> olhos felizes quicando com brilhos
      p = 1.f - smooth01((t - 0.9f) / 0.45f);
      f.happy = smooth01((t - 1.15f) / 0.3f);
      col = mixc(C_RED, C_GREEN, smooth01((t - 0.8f) / 0.5f));
      if (t > 1.3f && t < 3.9f) y_off = -fabsf(sinf((t - 1.3f) * 6.f)) * 13.f;
      fx_ring_col = C_GREEN;
      fx_ring_sweep = smooth01((t - 0.6f) / 0.8f);
      fx_ring_alpha = 0.95f * (1.f - smooth01((t - 3.2f) / 0.6f));
      fx_spark_t = t;
      fx_text_col = col;
      break;
    default:
      fx_text_col = col;
      break;
  }
  // olho -> X: a altura encolhe, o X cresce e o rosto "cai" um pouco
  f.h *= 1.f - p;
  y_off += 26.f * p;
  f.tilt += 6.f * p;
  draw_col = col;
  if (state == HAPPY) y_off = -fabsf(sinf(state_t * 5.5f)) * 12.f;  // quicando
  if (state == WAITING) {  // a cada 2,8 s as sobrancelhas dão um pulinho
    float p = fmodf(state_t, 2.8f);
    if (p < 0.45f) { float e = sinf(PI * p / 0.45f); brow_pop = 16.f * e; y_off = -6.f * e; }
  }
  if (state == CONFUSED) {  // tremida ao entrar e a cada 3,2 s
    float p = fmodf(state_t, 3.2f);
    x_off = sinf(p * 38.f) * 11.f * expf(-p * 5.f);
  }

  for (int i = 0; i < 2; i++) {
    float sgn = i == 0 ? -1.f : 1.f;  // 0 = esquerdo, 1 = direito
    float scale = i == 0 ? f.scaleL : f.scaleR;
    EyeShape &e = eyes[i];
    e.cx = N / 2.f + sgn * 95.f + look_x + x_off;
    e.cy = N / 2.f + look_y + y_off + sgn * f.tilt;
    e.hw = f.w * 0.5f * scale;
    float hh_full = f.h * 0.5f * scale;
    e.hh = fmaxf(hh_full * (1.f - 0.92f * blink), 3.f);
    e.r = fminf(f.r * scale, fminf(e.hw, e.hh));
    if (hh_full < 2.f) e.hw = 0;  // virou X: não desenha o olho

    e.lid = f.lid > 0.01f;
    e.slope = -sgn * tanf(f.slant);
    e.lid_y = e.cy - e.hh + f.lid * 2.f * e.hh;
    e.lid_norm = 1.f / sqrtf(1.f + e.slope * e.slope);

    e.carve = f.happy > 0.01f;
    e.carve_r = e.hw * 1.5f;
    e.carve_cy = e.cy + e.hh + e.carve_r - f.happy * e.hh * 1.25f;

    BrowShape &b = brows[i];
    float lift = (i == 0 ? f.liftL : f.liftR) + brow_pop;
    float ang = i == 0 ? f.angL : f.angR;
    float by = e.cy - hh_full - 26.f - lift;
    float half = e.hw * 0.85f;
    float inner_x = e.cx - sgn * half, outer_x = e.cx + sgn * half;
    b.ax = inner_x; b.ay = by - sinf(ang) * half;
    b.bx = outer_x; b.by = by + sinf(ang) * half;
    b.th = 7.f;
    b.alpha = f.brow;

    float k = 42.f * p;  // X
    float xcx = e.cx, xcy = N / 2.f + look_y + y_off + sgn * f.tilt;
    xarms[i * 2] = {xcx - k, xcy - k, xcx + k, xcy + k, 12.f, p > 0.02f ? 1.f : 0.f};
    xarms[i * 2 + 1] = {xcx + k, xcy - k, xcx - k, xcy + k, 12.f, p > 0.02f ? 1.f : 0.f};
  }
}

// ---------------------------------------------------------------- painel de rede
static void update_net(float dt) {
  RedeStatus ns = rede_status();
  if (ns != net_st) {
    if (ns == REDE_CONECTADA) {  // comemora: olhos felizes por 2,5 s
      before_celebrate = state == HAPPY ? IDLE : state;
      set_state(HAPPY);
      celebrating = true;
      celebrate_serial = state_serial;
    }
    net_st = ns;
    net_t = 0;
  }
  net_t += dt;
  if (celebrating && net_t > 2.5f) {
    celebrating = false;
    if (state_serial == celebrate_serial) set_state(before_celebrate);  // ninguém mandou outro estado
  }
  bool show = ns == REDE_CONECTANDO || ns == REDE_CAIU || (ns == REDE_CONECTADA && net_t < 7.f);
  net_ui += ((show ? 1.f : 0.f) - net_ui) * (1.f - expf(-dt * 5.f));
}

static void draw_net(uint16_t *buf, int y0, int rows) {
  // ícone
  float a[4] = {1, 0.15f, 0.15f, 0.15f};
  float sc = 1.f;
  Color c;
  if (net_st == REDE_CONECTADA) {  // arcos acendem de dentro para fora e o ícone dá um pulo
    c = {70, 255, 150};
    for (int k = 0; k < 3; k++) a[k + 1] = 0.15f + 0.85f * constrain((net_t - 0.12f * k) / 0.12f, 0.f, 1.f);
    if (net_t < 0.7f) sc = 1.f + 0.25f * sinf(PI * net_t / 0.7f);
  } else if (net_st == REDE_CAIU) {  // laranja piscando devagar
    c = {255, 150, 60};
    float on = sinf(net_t * 3.f) > 0 ? 1.f : 0.25f;
    for (int k = 0; k < 4; k++) a[k] = on;
  } else {  // procurando: arcos acendem em sequência
    c = {60, 200, 255};
    int ph = (int)(net_t * 3.f) % 4;
    for (int k = 0; k < 3; k++) if (ph > k) a[k + 1] = 1.f;
  }
  for (int k = 0; k < 4; k++) a[k] *= net_ui;
  draw_wifi(buf, y0, rows, N / 2.f, 108.f, sc, a, c);

  // log: últimas 3 linhas, a mais nova em destaque
  const int S = 2, TOP = 342, LH = 20;
  if (y0 + rows < TOP || y0 > TOP + 3 * LH) return;
  const char *lines[3];
  int n = rede_log_lines(lines, 3);
  for (int i = 0; i < n; i++) {
    float top = TOP + (3 - n + i) * LH;
    float dy = top + 7 * S - N / 2.f;
    float maxw = 2.f * sqrtf(fmaxf(222.f * 222.f - dy * dy, 0.f)) - 16.f;  // cabe no círculo
    bool newest = i == n - 1;
    Color tc = newest ? Color{225, 235, 245} : Color{110, 135, 160};
    draw_text(buf, y0, rows, lines[i], N / 2.f, top, S, maxw, tc, net_ui);
  }
}

static int which = 0;  // buffer da próxima faixa

static void render_image() {
  for (int y0 = 0; y0 < LCD_H; y0 += STRIP) {
    int rows = min(STRIP, LCD_H - y0);
    xSemaphoreTake(free_bufs, portMAX_DELAY);
    uint16_t *buf = bufs[which];
    which ^= 1;
    memcpy(buf, img_fb + y0 * N, N * rows * 2);  // PSRAM -> RAM interna (o DMA lê daqui)
    board_draw(board, 0, y0, N, y0 + rows, buf);
  }
}

// Decodifica o JPEG e centraliza na tela. Imagens grandes são reduzidas por
// 1/2, 1/4 ou 1/8 (o que o decodificador faz de graça) até o lado menor
// ficar perto de 466, para preencher a tela redonda; o excesso é cortado.
static bool show_image(const uint8_t *jpg, size_t len, float secs, String &msg) {
  esp_jpeg_image_cfg_t cfg = {};
  cfg.indata = (uint8_t *)jpg;
  cfg.indata_size = len;
  cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
  cfg.flags.swap_color_bytes = 1;
  esp_jpeg_image_output_t info;
  if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK) {
    msg = "JPEG invalido (use JPEG baseline, nao progressivo)";
    return false;
  }
  int s = 0;
  while (s < 3 && min(info.width, info.height) >> (s + 1) >= N) s++;
  int w = (info.width + (1 << s) - 1) >> s, h = (info.height + (1 << s) - 1) >> s;
  if (max(w, h) > 4 * N) { msg = "imagem grande demais"; return false; }
  size_t cap = (size_t)(w + 16) * (h + 16) * 2;
  uint16_t *tmp = (uint16_t *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
  if (!img_fb) img_fb = (uint16_t *)heap_caps_malloc(N * N * 2, MALLOC_CAP_SPIRAM);
  if (!tmp || !img_fb) { free(tmp); msg = "sem memoria"; return false; }
  cfg.out_scale = (esp_jpeg_image_scale_t)s;
  cfg.outbuf = (uint8_t *)tmp;
  cfg.outbuf_size = cap;
  cfg.priv.read = 0;
  if (esp_jpeg_decode(&cfg, &info) != ESP_OK) {
    free(tmp);
    msg = "falha ao decodificar o JPEG";
    return false;
  }
  w = info.width; h = info.height;
  memset(img_fb, 0, N * N * 2);
  int ox = (N - w) / 2, oy = (N - h) / 2;  // negativo = corta as bordas
  int x0 = max(0, -ox), x1 = min(w, N - ox);
  for (int y = max(0, -oy); y < min(h, N - oy); y++)
    memcpy(img_fb + (y + oy) * N + x0 + ox, tmp + y * w + x0, (x1 - x0) * 2);
  free(tmp);

  img_active = true;
  img_drawn = false;
  img_until = millis() + (uint32_t)(secs * 1000.f);
  msg = String(w) + "x" + String(h);
  Serial.printf("imagem: %s por %.1f s\n", msg.c_str(), secs);
  return true;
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

// glitch: desloca faixas de linhas para os lados (muda a cada quadro)
static uint32_t glitch_seed = 0;
static void glitch_strip(uint16_t *buf, int y0, int rows) {
  for (int r = 0; r < rows; r++) {
    uint32_t band = (uint32_t)(y0 + r + (glitch_seed & 15)) / 14;
    uint32_t h = band * 2654435761u ^ glitch_seed * 40503u;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    if (h % 100 >= 45) continue;
    int dx = (int)((h >> 8) % 71) - 35;
    uint16_t *row = buf + r * N;
    if (dx > 0) { memmove(row + dx, row, (N - dx) * 2); memset(row, 0, dx * 2); }
    else if (dx < 0) { dx = -dx; memmove(row, row + dx, (N - dx) * 2); memset(row + N - dx, 0, dx * 2); }
  }
}

// nome do alvo embaixo dos olhos: grande até caber, depois menor, depois cortado com ".."
static void draw_alvo(uint16_t *buf, int y0, int rows, Color c, float alpha) {
  const float top = 340.f, R = 196.f;  // R: por dentro do anel da borda
  if (!alvo[0] || alpha < 0.01f || y0 + rows < top || y0 > top + 21) return;
  auto fit = [&](int k) {
    float dy = top + 7 * k - N / 2.f;
    return (int)((2.f * sqrtf(fmaxf(R * R - dy * dy, 0.f)) - 8.f) / (6 * k));
  };
  int len = strlen(alvo), k = 3, maxc = fit(3);
  if (len > maxc) { k = 2; maxc = fit(2); }
  char s[41];
  strcpy(s, alvo);
  if (len > maxc) { s[maxc - 2] = '.'; s[maxc - 1] = '.'; s[maxc] = 0; }
  draw_text(buf, y0, rows, s, N / 2.f, top, k, 1e9f, c, alpha);
}

static void draw_effects(uint16_t *buf, int y0, int rows) {
  const float cx = N / 2.f;
  for (const BrowShape &b : xarms)
    if (b.alpha > 0.01f)
      draw_sdf(buf, y0, rows, fminf(b.ax, b.bx) - b.th, fminf(b.ay, b.by) - b.th,
               fmaxf(b.ax, b.bx) + b.th, fmaxf(b.ay, b.by) + b.th, draw_col, b.alpha,
               [&b](float x, float y) { return brow_sdf(b, x, y); });
  if (fx_arrow > 0.01f) {  // seta para baixo no topo
    float ty = 68.f + fx_arrow_y;
    draw_sdf(buf, y0, rows, cx - 27, ty - 1, cx + 27, ty + 33, C_RED, fx_arrow, [&](float x, float y) {
      const float hw = 26.f, h = 32.f, inv = 1.f / sqrtf(h * h + hw * hw);
      float dx = fabsf(x - cx), dy = y - ty;
      return fmaxf(-dy, (dx * h + dy * hw - hw * h) * inv);
    });
  }
  if (fx_bang > 0.01f) {  // "!" entre os olhos
    EyeShape bar = {cx, N / 2.f - 10, 9, 34, 9, false, 0, 0, 0, false, 0, 0};
    draw_sdf(buf, y0, rows, cx - 9, bar.cy - 34, cx + 9, bar.cy + 34, draw_col, fx_bang,
             [&bar](float x, float y) { return eye_sdf(bar, x, y); });
    float dy0 = N / 2.f + 48;
    draw_sdf(buf, y0, rows, cx - 10, dy0 - 10, cx + 10, dy0 + 10, draw_col, fx_bang, [&](float x, float y) {
      return sqrtf((x - cx) * (x - cx) + (y - dy0) * (y - dy0)) - 10.f;
    });
  }
  if (fx_spark_t >= 0) {  // brilhos estourando em volta
    static const int16_t SPOTS[6][2] = {{-175, -95}, {-40, -150}, {150, -120}, {185, 40}, {-170, 70}, {40, 140}};
    float fade = 1.f - smooth01((fx_spark_t - 3.2f) / 0.6f);
    for (int i = 0; i < 6; i++) {
      float ti = fx_spark_t - (1.25f + i * 0.12f);
      if (ti < 0 || fade < 0.01f) continue;
      float s = ti < 0.25f ? smooth01(ti / 0.25f) * 1.25f : 1.25f - 0.25f * smooth01((ti - 0.25f) / 0.2f);
      float R = 16.f * s, th = 3.f * s + 0.5f, px = cx + SPOTS[i][0], py = N / 2.f + SPOTS[i][1];
      float ca = cosf(ti * 2.f) * R, sa = sinf(ti * 2.f) * R;
      BrowShape a = {px - ca, py - sa, px + ca, py + sa, th, 1}, b = {px + sa, py - ca, px - sa, py + ca, th, 1};
      draw_sdf(buf, y0, rows, px - R - th, py - R - th, px + R + th, py + R + th, C_SPARK, fade,
               [&](float x, float y) { return fminf(brow_sdf(a, x, y), brow_sdf(b, x, y)); });
    }
  }
}

static void render() {
  build_shapes();
  glitch_seed++;
  Color col = draw_col;
  for (int y0 = 0; y0 < LCD_H; y0 += STRIP) {
    int rows = min(STRIP, LCD_H - y0);
    xSemaphoreTake(free_bufs, portMAX_DELAY);
    uint16_t *buf = bufs[which];
    which ^= 1;
    memset(buf, 0, N * rows * 2);

    if (cur.ring > 0.01f) draw_ring(buf, y0, rows, ring_head, cur.ring, col);
    if (fx_ring_alpha > 0.01f) draw_ring_arc(buf, y0, rows, fx_ring_sweep, fx_ring_alpha, fx_ring_col);
    if (state == ST_RECOVERED && state_t < 0.7f) draw_ring_arc(buf, y0, rows, 1.f, 0.35f, C_RED);
    for (int i = 0; i < 2; i++) {
      const EyeShape &e = eyes[i];
      if (e.hw > 0)
        draw_sdf(buf, y0, rows, e.cx - e.hw, e.cy - e.hh, e.cx + e.hw, e.cy + e.hh, col, 1.f,
                 [&e](float x, float y) { return eye_sdf(e, x, y); });
      const BrowShape &b = brows[i];
      if (b.alpha > 0.01f)
        draw_sdf(buf, y0, rows, fminf(b.ax, b.bx) - b.th, fminf(b.ay, b.by) - b.th,
                 fmaxf(b.ax, b.bx) + b.th, fmaxf(b.ay, b.by) + b.th, col, b.alpha,
                 [&b](float x, float y) { return brow_sdf(b, x, y); });
    }
    draw_effects(buf, y0, rows);
    draw_alvo(buf, y0, rows, fx_text_col, fx_text_alpha);
    if (net_ui > 0.01f) draw_net(buf, y0, rows);
    if (fx_glitch) glitch_strip(buf, y0, rows);
    board_draw(board, 0, y0, N, y0 + rows, buf);
  }
}

// ---------------------------------------------------------------- comandos
// Mesmo vocabulário para serial e rede: nome do estado, 1..8, nome de evento de
// monitoração (monitoring.target.down...) ou "auto". alvo_arg: nome do alvo (opcional).
// Devolve a mensagem de resultado; ok=false se o comando não existe.
static String run_command(String cmd, bool &ok, String alvo_arg = "") {
  cmd.trim();
  int sp = cmd.indexOf(' ');  // serial: "fora_do_ar api.exemplo.com"
  if (sp > 0 && alvo_arg.isEmpty()) { alvo_arg = cmd.substring(sp + 1); alvo_arg.trim(); cmd = cmd.substring(0, sp); }
  cmd.toLowerCase();
  ok = true;
  for (const auto &a : EVENT_ALIASES)
    if (cmd == a.event) {
      set_state(a.state, alvo_arg.c_str());
      return STATE_NAMES[state];
    }
  if (cmd == "auto") {
    auto_cycle = !auto_cycle;
    last_change = millis();
    return String("troca automatica ") + (auto_cycle ? "ligada" : "desligada");
  }
  if (cmd.length() == 1 && cmd[0] >= '1' && cmd[0] < '1' + NSTATES) {
    set_state((State)(cmd[0] - '1'), alvo_arg.c_str());
    return STATE_NAMES[state];
  }
  for (int i = 0; i < NSTATES; i++)
    if (cmd == STATE_NAMES[i]) {
      set_state((State)i, alvo_arg.c_str());
      return STATE_NAMES[i];
    }
  ok = false;
  return "estado desconhecido: " + cmd;
}

static void handle_serial() {
  static String line;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch != '\n' && ch != '\r') { line += ch; continue; }
    if (line.length()) {
      bool ok;
      String msg = run_command(line, ok);
      if (!ok || msg.startsWith("troca")) Serial.println(msg);
    }
    line = "";
  }
}

// ponte para rede.cpp
static bool net_set_state(const String &name, const String &alvo_arg, String &msg) {
  bool ok;
  msg = run_command(name, ok, alvo_arg);
  if (ok) auto_cycle = false;  // a partir do primeiro comando, quem manda é o agente
  return ok;
}
static const char *net_get_state() { return STATE_NAMES[state]; }
static const char *net_get_alvo() { return alvo; }

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n=== olhos de robo ===");

  free_bufs = xSemaphoreCreateCounting(2, 2);
  for (auto &b : bufs) {
    b = (uint16_t *)heap_caps_malloc(N * STRIP * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(b);
  }
  ring_init();
  board_lcd_init(board, on_done, N * STRIP * 2);
  Serial.printf("Tela: %s | Touch: %s\n", board.is_sh8601 ? "SH8601" : "CO5300",
                board_touch_init() ? "OK" : "nao respondeu");
  Serial.println("Comandos: ocioso | aguardando | processando | feliz | confuso | fora_do_ar | erro |"
                 " recuperado | 1..8 | auto  (opcional: nome do alvo depois do estado)");

  // com Wi-Fi configurado a troca automática começa desligada: o agente comanda
  auto_cycle = !rede_begin(net_set_state, net_get_state, STATE_NAMES, NSTATES);
  rede_set_image_handler(show_image);
  rede_set_alvo_getter(net_get_alvo);

  cur = target_for(IDLE);
  set_state(IDLE);
}

void loop() {
  static uint32_t last_us = micros();
  static bool was_touching = false;
  static uint32_t fps_t0 = millis();
  static int frames = 0;

  uint32_t now = micros();
  float dt = fminf((now - last_us) / 1e6f, 0.1f);
  last_us = now;

  uint16_t tx, ty;
  bool touching = board_read_touch(&tx, &ty);
  if (touching && !was_touching) {
    if (img_active) img_active = false;  // toque tira a imagem
    else set_state((State)((state + 1) % NSTATES));  // passa também pelos de monitoração
  }
  was_touching = touching;

  handle_serial();
  rede_loop();
  update_net(dt);
  if (auto_cycle && millis() - last_change > AUTO_MS) set_state((State)((state + 1) % NSTATES));

  if (img_active && (int32_t)(millis() - img_until) >= 0) img_active = false;

  update(dt);
  if (!img_active) {
    render();
  } else if (!img_drawn) {  // imagem parada: desenha uma vez e só espera
    render_image();
    img_drawn = true;
  } else {
    delay(5);
  }

  frames++;
  if (millis() - fps_t0 >= 30000) {
    Serial.printf("fps: %.1f\n", frames * 1000.f / (millis() - fps_t0));
    frames = 0;
    fps_t0 = millis();
  }
}
