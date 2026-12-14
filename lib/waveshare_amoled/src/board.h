// Inicialização da Waveshare ESP32-S3-Touch-AMOLED-1.43 (tela QSPI + touch FT3168)
#pragma once
#include <Arduino.h>
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

#define LCD_W 466
#define LCD_H 466

struct Board {
  esp_lcd_panel_handle_t panel = nullptr;
  esp_lcd_panel_io_handle_t io = nullptr;
  int x_offset = 0;  // CO5300 precisa de +6 na coluna
  uint8_t lcd_id = 0;
  bool is_sh8601 = false;
};

// on_done é chamado (em ISR) ao fim de cada transferência de cor via DMA.
// max_transfer_bytes = maior bloco que será enviado de uma vez.
void board_lcd_init(Board &b, esp_lcd_panel_io_color_trans_done_cb_t on_done, size_t max_transfer_bytes);

// Envia um bloco de pixels (RGB565 já com bytes trocados). x/y em coordenadas
// da tela; x1/y1 exclusivos; o painel exige coordenadas pares.
void board_draw(const Board &b, int x0, int y0, int x1, int y1, const void *pixels);
bool board_set_brightness(const Board &b, uint8_t percent);

bool board_touch_init();
bool board_read_touch(uint16_t *x, uint16_t *y);
bool board_accel_init();
bool board_read_accel(float &x, float &y, float &z);
int board_battery_mv();
