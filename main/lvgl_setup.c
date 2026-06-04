#include "lvgl_setup.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io_additions.h"
#include "esp_lcd_st7701.h"
#include "driver/ledc.h"
#include "assert.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"

static const char *TAG = "LVGL_SETUP";

#define BSP_LCD_H_RES               (320)
#define BSP_LCD_V_RES               (840)
#define BSP_LCD_BL                  (46)
#define EXAMPLE_LCD_IO_SPI_CS       (45)
#define EXAMPLE_LCD_IO_SPI_SCK      (39)
#define EXAMPLE_LCD_IO_SPI_SDO      (40)
#define EXAMPLE_LCD_IO_RGB_DE       (7)
#define EXAMPLE_LCD_IO_RGB_PCLK     (6)
#define EXAMPLE_LCD_IO_RGB_VSYNC    (4)
#define EXAMPLE_LCD_IO_RGB_HSYNC    (5)
#define EXAMPLE_LCD_IO_RGB_R0       (12)
#define EXAMPLE_LCD_IO_RGB_R1       (11)
#define EXAMPLE_LCD_IO_RGB_R2       (8)
#define EXAMPLE_LCD_IO_RGB_R3       (16)
#define EXAMPLE_LCD_IO_RGB_R4       (15)
#define EXAMPLE_LCD_IO_RGB_G0       (0)
#define EXAMPLE_LCD_IO_RGB_G1       (14)
#define EXAMPLE_LCD_IO_RGB_G2       (10)
#define EXAMPLE_LCD_IO_RGB_G3       (9)
#define EXAMPLE_LCD_IO_RGB_G4       (3)
#define EXAMPLE_LCD_IO_RGB_G5       (13)
#define EXAMPLE_LCD_IO_RGB_B0       (48)
#define EXAMPLE_LCD_IO_RGB_B1       (47)
#define EXAMPLE_LCD_IO_RGB_B2       (1)
#define EXAMPLE_LCD_IO_RGB_B3       (21)
#define EXAMPLE_LCD_IO_RGB_B4       (41)
#define BSP_LCD_DRAW_BUFF_SIZE      (BSP_LCD_H_RES * 50) 

static const st7701_lcd_init_cmd_t lcd_init_cmds[] = 
{
  {0xFF,(uint8_t []){0x77,0x01,0x00,0x00,0x13},5,0},
  {0xEF,(uint8_t []){0x08},1,0},
  {0xFF,(uint8_t []){0x77,0x01,0x00,0x00,0x10},5,0},
  {0xC0,(uint8_t []){0xE5,0x02},2,0},
  {0xC1,(uint8_t []){0x15,0x0A},2,0},
  {0xC2,(uint8_t []){0x07,0x02},2,0},
  {0xCC,(uint8_t []){0x10},1,0},
  {0xB0,(uint8_t []){0x00,0x08,0x51,0x0D,0xCE,0x06,0x00,0x08,0x08,0x24,0x05,0xD0,0x0F,0x6F,0x36,0x1F},16,0},
  {0xB1,(uint8_t []){0x00,0x10,0x4F,0x0C,0x11,0x05,0x00,0x07,0x07,0x18,0x02,0xD3,0x11,0x6E,0x34,0x1F},16,0},
  {0xFF,(uint8_t []){0x77,0x01,0x00,0x00,0x11},5,0},
  {0xB0,(uint8_t []){0x4D},1,0},
  {0xB1,(uint8_t []){0x37},1,0},
  {0xB2,(uint8_t []){0x87},1,0},
  {0xB3,(uint8_t []){0x80},1,0},
  {0xB5,(uint8_t []){0x4A},1,0},
  {0xB7,(uint8_t []){0x85},1,0},
  {0xB8,(uint8_t []){0x21},1,0},
  {0xB9,(uint8_t []){0x00,0x13},2,0},
  {0xC0,(uint8_t []){0x09},1,0},
  {0xC1,(uint8_t []){0x78},1,0},
  {0xC2,(uint8_t []){0x78},1,0},
  {0xD0,(uint8_t []){0x88},1,0},
  {0xE0,(uint8_t []){0x80,0x00,0x02},3,100},
  {0xE1,(uint8_t []){0x0F,0xA0,0x00,0x00,0x10,0xA0,0x00,0x00,0x00,0x60,0x60},11,0},
  {0xE2,(uint8_t []){0x30,0x30,0x60,0x60,0x45,0xA0,0x00,0x00,0x46,0xA0,0x00,0x00,0x00},13,0},
  {0xE3,(uint8_t []){0x00,0x00,0x33,0x33},4,0},
  {0xE4,(uint8_t []){0x44,0x44},2,0},
  {0xE5,(uint8_t []){0x0F,0x4A,0xA0,0xA0,0x11,0x4A,0xA0,0xA0,0x13,0x4A,0xA0,0xA0,0x15,0x4A,0xA0,0xA0},16,0},
  {0xE6,(uint8_t []){0x00,0x00,0x33,0x33},4,0},
  {0xE7,(uint8_t []){0x44,0x44},2,0},
  {0xE8,(uint8_t []){0x10,0x4A,0xA0,0xA0,0x12,0x4A,0xA0,0xA0,0x14,0x4A,0xA0,0xA0,0x16,0x4A,0xA0,0xA0},16,0},
  {0xEB,(uint8_t []){0x02,0x00,0x4E,0x4E,0xEE,0x44,0x00},7,0},
  {0xED,(uint8_t []){0xFF,0xFF,0x04,0x56,0x72,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x27,0x65,0x40,0xFF,0xFF},16,0},
  {0xEF,(uint8_t []){0x08,0x08,0x08,0x40,0x3F,0x64},6,0},
  {0xFF,(uint8_t []){0x77,0x01,0x00,0x00,0x13},5,0},
  {0xE8,(uint8_t []){0x00,0x0E},2,0},
  {0xFF,(uint8_t []){0x77,0x01,0x00,0x00,0x00},5,0},
  {0x11,(uint8_t []){0x00},0,120},
  {0xFF,(uint8_t []){0x77,0x01,0x00,0x00,0x13},5,0},
  {0xE8,(uint8_t []){0x00,0x0C},2,10},
  {0xE8,(uint8_t []){0x00,0x00},2,0},
  {0xFF,(uint8_t []){0x77,0x01,0x00,0x00,0x00},5,0},
  {0x3A,(uint8_t []){0x55},1,0},
  {0x36,(uint8_t []){0x00},1,0},
  {0x35,(uint8_t []){0x00},1,0},
  {0x29,(uint8_t []){0x00},0,20},
};

esp_err_t bsp_display_brightness_init(void)
{
    const ledc_channel_config_t LCD_backlight_channel = {
        .gpio_num = BSP_LCD_BL,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = 0,
        .duty = 1023,
        .hpoint = 0
    };
    const ledc_timer_config_t LCD_backlight_timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = 0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK
    };

    ESP_ERROR_CHECK(ledc_timer_config(&LCD_backlight_timer));
    ESP_ERROR_CHECK(ledc_channel_config(&LCD_backlight_channel));
    return ESP_OK;
}

esp_err_t bsp_display_brightness_set(int brightness_percent)
{
    if (brightness_percent > 100) {
        brightness_percent = 100;
    }
    if (brightness_percent < 0) {
        brightness_percent = 0;
    }

    uint32_t duty_cycle = 1023 - (1023 * brightness_percent) / 100;
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty_cycle));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
    return ESP_OK;
}

lv_display_t *bsp_display_start(void)
{
    ESP_LOGI(TAG, "Starting Display BSP");

    lvgl_port_cfg_t lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    // MATCH WORKING EXAMPLE: Slow down internal timer to free bus
    lvgl_port_cfg.timer_period_ms = 40; 
    ESP_ERROR_CHECK(lvgl_port_init(&lvgl_port_cfg));

    bsp_display_brightness_init();

    spi_line_config_t line_config = 
    {
        .cs_io_type = IO_TYPE_GPIO,
        .cs_gpio_num = EXAMPLE_LCD_IO_SPI_CS,
        .scl_io_type = IO_TYPE_GPIO,
        .scl_gpio_num = EXAMPLE_LCD_IO_SPI_SCK,
        .sda_io_type = IO_TYPE_GPIO,
        .sda_gpio_num = EXAMPLE_LCD_IO_SPI_SDO,
        .io_expander = NULL,
    };
    esp_lcd_panel_io_3wire_spi_config_t io_config = ST7701_PANEL_IO_3WIRE_SPI_CONFIG(line_config, 0);
    esp_lcd_panel_io_handle_t io_handle = NULL;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_3wire_spi(&io_config, &io_handle));

    esp_lcd_rgb_panel_config_t rgb_config = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {
            .pclk_hz = 18 * 1000 * 1000,
            .h_res = BSP_LCD_H_RES,
            .v_res = BSP_LCD_V_RES,
            .hsync_back_porch = 30,
            .hsync_front_porch = 30,
            .hsync_pulse_width = 6,
            .vsync_back_porch = 20,
            .vsync_front_porch = 20,
            .vsync_pulse_width = 40, 
        },
        .data_width = 16,
        .num_fbs = 2,
        .bounce_buffer_size_px = 10 * BSP_LCD_H_RES, 
        .hsync_gpio_num = EXAMPLE_LCD_IO_RGB_HSYNC,
        .vsync_gpio_num = EXAMPLE_LCD_IO_RGB_VSYNC,
        .de_gpio_num = EXAMPLE_LCD_IO_RGB_DE,
        .pclk_gpio_num = EXAMPLE_LCD_IO_RGB_PCLK,
        .disp_gpio_num = -1,
        .data_gpio_nums = {
            EXAMPLE_LCD_IO_RGB_B0,
            EXAMPLE_LCD_IO_RGB_B1,
            EXAMPLE_LCD_IO_RGB_B2,
            EXAMPLE_LCD_IO_RGB_B3,
            EXAMPLE_LCD_IO_RGB_B4,
            EXAMPLE_LCD_IO_RGB_G0,
            EXAMPLE_LCD_IO_RGB_G1,
            EXAMPLE_LCD_IO_RGB_G2,
            EXAMPLE_LCD_IO_RGB_G3,
            EXAMPLE_LCD_IO_RGB_G4,
            EXAMPLE_LCD_IO_RGB_G5,
            EXAMPLE_LCD_IO_RGB_R0,
            EXAMPLE_LCD_IO_RGB_R1,
            EXAMPLE_LCD_IO_RGB_R2,
            EXAMPLE_LCD_IO_RGB_R3,
            EXAMPLE_LCD_IO_RGB_R4,
        },
        .flags = {
            .fb_in_psram = true,
        },
    };
    st7701_vendor_config_t vendor_config = 
    {
        .rgb_config = &rgb_config,
        .init_cmds = lcd_init_cmds,
        .init_cmds_size = sizeof(lcd_init_cmds) / sizeof(st7701_lcd_init_cmd_t),
        .flags = 
        {
        .mirror_by_cmd = 0,
        .enable_io_multiplex = 1,
        },
    };
    const esp_lcd_panel_dev_config_t panel_config = 
    {
        .reset_gpio_num = -1,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor_config,
    };     
    esp_lcd_panel_handle_t disp_panel = NULL;
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7701(io_handle, &panel_config, &disp_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(disp_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(disp_panel));

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io_handle,
        .panel_handle = disp_panel,
        .control_handle = NULL,
        .buffer_size = BSP_LCD_DRAW_BUFF_SIZE,
        .double_buffer = 1,
        .hres = BSP_LCD_H_RES,
        .vres = BSP_LCD_V_RES,
        .monochrome = false,
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_dma = true,
            .buff_spiram = false,
            .swap_bytes = false,
            .sw_rotate = false,
        }
    };

    lvgl_port_display_rgb_cfg_t rgb_disp_cfg = {
        .flags = {
            .bb_mode = true,
            .avoid_tearing = false,
        }
    };
    return lvgl_port_add_disp_rgb(&disp_cfg, &rgb_disp_cfg);
}

bool bsp_display_lock(uint32_t timeout_ms)
{
    return lvgl_port_lock(timeout_ms);
}

void bsp_display_unlock(void)
{
    lvgl_port_unlock();
}
