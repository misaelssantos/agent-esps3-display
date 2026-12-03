// Teste de bancada: Waveshare ESP32-S3-Touch-AMOLED-1.43
// - Detecta o controlador da tela (SH8601 ou CO5300)
// - Mostra barras de cor; tocar na tela desenha pontos; tocar no quadrado
//   branco limpa a tela
// - Log na serial USB a 115200
#include <Arduino.h>
#include "board.h"

#define CHUNK_ROWS 32  // linhas por transferência DMA

static Board board;
static SemaphoreHandle_t dma_done;
static uint16_t *dma_buf;

static bool IRAM_ATTR on_trans_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(dma_done, &woken);
  return woken == pdTRUE;
}

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  uint16_t c = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  return __builtin_bswap16(c);  // o painel espera MSB primeiro
}

// Preenche retângulo; o painel exige coordenadas alinhadas em 2
static void fill_rect(int x, int y, int w, int h, uint16_t color) {
  int x1 = max(x & ~1, 0), y1 = max(y & ~1, 0);
  int x2 = min((x + w + 1) & ~1, LCD_W), y2 = min((y + h + 1) & ~1, LCD_H);
  int cw = x2 - x1;
  if (cw <= 0 || y2 <= y1) return;
  for (int row = y1; row < y2; row += CHUNK_ROWS) {
    int rows = min(CHUNK_ROWS, y2 - row);
    xSemaphoreTake(dma_done, portMAX_DELAY);
    for (int i = 0; i < cw * rows; i++) dma_buf[i] = color;
    board_draw(board, x1, row, x2, row + rows, dma_buf);
  }
}

static void draw_test_screen() {
  const uint16_t bars[] = {
    rgb565(255, 0, 0), rgb565(0, 255, 0), rgb565(0, 0, 255),
    rgb565(255, 255, 0), rgb565(0, 255, 255), rgb565(255, 0, 255),
    rgb565(255, 255, 255), rgb565(0, 0, 0)};
  int bh = (LCD_H + 7) / 8;
  for (int i = 0; i < 8; i++) fill_rect(0, i * bh, LCD_W, bh, bars[i]);
}

static void clear_screen() {
  fill_rect(0, 0, LCD_W, LCD_H, rgb565(0, 0, 0));
  fill_rect(110, 110, 30, 30, rgb565(255, 255, 255));  // "botão" limpar
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n=== AMOLED 1.43 teste ===");
  Serial.printf("PSRAM: %u bytes, Flash: %u bytes\n", ESP.getPsramSize(), ESP.getFlashChipSize());

  dma_done = xSemaphoreCreateBinary();
  xSemaphoreGive(dma_done);
  dma_buf = (uint16_t *)heap_caps_malloc(LCD_W * CHUNK_ROWS * 2, MALLOC_CAP_DMA);
  assert(dma_buf);

  board_lcd_init(board, on_trans_done, LCD_W * CHUNK_ROWS * 2);
  Serial.printf("ID da tela: 0x%02X -> %s\n", board.lcd_id, board.is_sh8601 ? "SH8601" : "CO5300");
  Serial.printf("Touch FT3168: %s\n", board_touch_init() ? "OK" : "nao respondeu");
  draw_test_screen();
  Serial.println("Barras de cor desenhadas. Toque na tela para desenhar.");
}

void loop() {
  static bool first_touch = true;
  uint16_t x, y;
  if (board_read_touch(&x, &y)) {
    if (first_touch) { clear_screen(); first_touch = false; }
    if (x >= 100 && x < 150 && y >= 100 && y < 150) clear_screen();
    else fill_rect(x - 5, y - 5, 10, 10, rgb565(0, 200, 255));
    Serial.printf("touch x=%u y=%u\n", x, y);
  }
  delay(10);
}
