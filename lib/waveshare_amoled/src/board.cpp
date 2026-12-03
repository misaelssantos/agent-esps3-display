#include "board.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_lcd_sh8601.h"
#include "read_lcd_id_bsp.h"

// Pinos (lcd_config.h do exemplo oficial da Waveshare)
#define PIN_LCD_CS   GPIO_NUM_9
#define PIN_LCD_CLK  10
#define PIN_LCD_D0   11
#define PIN_LCD_D1   12
#define PIN_LCD_D2   13
#define PIN_LCD_D3   14
#define PIN_LCD_RST  GPIO_NUM_21
#define PIN_TP_SDA   GPIO_NUM_47
#define PIN_TP_SCL   GPIO_NUM_48
#define FT3168_ADDR  0x38
#define SH8601_ID    0x86

static const sh8601_lcd_init_cmd_t sh8601_init[] = {
  {0x11, (uint8_t[]){0x00}, 0, 120},
  {0x44, (uint8_t[]){0x01, 0xD1}, 2, 0},
  {0x35, (uint8_t[]){0x00}, 1, 0},
  {0x53, (uint8_t[]){0x20}, 1, 10},
  {0x51, (uint8_t[]){0x00}, 1, 10},
  {0x29, (uint8_t[]){0x00}, 0, 10},
  {0x51, (uint8_t[]){0xFF}, 1, 0},
};
static const sh8601_lcd_init_cmd_t co5300_init[] = {
  {0x11, (uint8_t[]){0x00}, 0, 80},
  {0xC4, (uint8_t[]){0x80}, 1, 0},
  {0x53, (uint8_t[]){0x20}, 1, 1},
  {0x63, (uint8_t[]){0xFF}, 1, 1},
  {0x51, (uint8_t[]){0x00}, 1, 1},
  {0x29, (uint8_t[]){0x00}, 0, 10},
  {0x51, (uint8_t[]){0xFF}, 1, 0},
};

void board_lcd_init(Board &b, esp_lcd_panel_io_color_trans_done_cb_t on_done, size_t max_transfer_bytes) {
  b.lcd_id = read_lcd_id();
  b.is_sh8601 = (b.lcd_id == SH8601_ID);
  b.x_offset = b.is_sh8601 ? 0 : 6;

  spi_bus_config_t bus = SH8601_PANEL_BUS_QSPI_CONFIG(PIN_LCD_CLK, PIN_LCD_D0, PIN_LCD_D1,
                                                      PIN_LCD_D2, PIN_LCD_D3, (int)max_transfer_bytes + 64);
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

  // mesmo conteúdo de SH8601_PANEL_IO_QSPI_CONFIG (a macro não compila em C++)
  esp_lcd_panel_io_handle_t io = nullptr;
  esp_lcd_panel_io_spi_config_t io_cfg = {};
  io_cfg.cs_gpio_num = PIN_LCD_CS;
  io_cfg.dc_gpio_num = GPIO_NUM_NC;
  io_cfg.spi_mode = 0;
  io_cfg.pclk_hz = 40 * 1000 * 1000;
  io_cfg.trans_queue_depth = 10;
  io_cfg.on_color_trans_done = on_done;
  io_cfg.lcd_cmd_bits = 32;
  io_cfg.lcd_param_bits = 8;
  io_cfg.flags.quad_mode = true;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &io));

  sh8601_vendor_config_t vendor = {};
  vendor.init_cmds = b.is_sh8601 ? sh8601_init : co5300_init;
  vendor.init_cmds_size = b.is_sh8601 ? sizeof(sh8601_init) / sizeof(sh8601_init[0])
                                      : sizeof(co5300_init) / sizeof(co5300_init[0]);
  vendor.flags.use_qspi_interface = 1;

  esp_lcd_panel_dev_config_t panel_cfg = {};
  panel_cfg.reset_gpio_num = PIN_LCD_RST;
  panel_cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  panel_cfg.bits_per_pixel = 16;
  panel_cfg.vendor_config = &vendor;
  ESP_ERROR_CHECK(esp_lcd_new_panel_sh8601(io, &panel_cfg, &b.panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(b.panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(b.panel));
  ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(b.panel, true));
}

void board_draw(const Board &b, int x0, int y0, int x1, int y1, const void *pixels) {
  esp_lcd_panel_draw_bitmap(b.panel, x0 + b.x_offset, y0, x1 + b.x_offset, y1, pixels);
}

static i2c_master_dev_handle_t touch_dev = nullptr;

// O FT3168 ignora (NACK) uma leitura a cada ~15 s parado; a próxima funciona.
// Por isso a falha é tratada como "sem toque" e o log da tag i2c.master fica mudo.
bool board_touch_init() {
  i2c_master_bus_config_t bus_cfg = {};
  bus_cfg.i2c_port = I2C_NUM_0;
  bus_cfg.sda_io_num = PIN_TP_SDA;
  bus_cfg.scl_io_num = PIN_TP_SCL;
  bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
  bus_cfg.glitch_ignore_cnt = 7;
  bus_cfg.flags.enable_internal_pullup = true;
  i2c_master_bus_handle_t bus;
  if (i2c_new_master_bus(&bus_cfg, &bus) != ESP_OK) return false;

  i2c_device_config_t dev_cfg = {};
  dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  dev_cfg.device_address = FT3168_ADDR;
  dev_cfg.scl_speed_hz = 300000;
  if (i2c_master_bus_add_device(bus, &dev_cfg, &touch_dev) != ESP_OK) return false;

  esp_log_level_set("i2c.master", ESP_LOG_NONE);
  uint8_t normal_mode[] = {0x00, 0x00};
  return i2c_master_transmit(touch_dev, normal_mode, sizeof(normal_mode), 50) == ESP_OK;
}

bool board_read_touch(uint16_t *x, uint16_t *y) {
  uint8_t reg = 0x02, d[5];
  if (i2c_master_transmit_receive(touch_dev, &reg, 1, d, sizeof(d), 50) != ESP_OK) return false;
  uint8_t n = d[0], *p = d + 1;
  if (n == 0 || n > 2) return false;
  *x = ((p[0] & 0x0F) << 8) | p[1];
  *y = ((p[2] & 0x0F) << 8) | p[3];
  return *x < LCD_W && *y < LCD_H;
}
