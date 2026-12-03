#include "display.h"
#include "pins.h"
#include "spi_bus.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io_additions.h"
#include "esp_lcd_io_i2c.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st7701.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_timer.h"
#include "lvgl.h"

// Guition ESP32-S3-4848S040: ST7701S RGB panel (3-wire SPI command bus shared
// with the microSD socket), GT911 touch on I2C and PWM backlight.
static const char *tag = "display";
static esp_lcd_panel_handle_t panel;
static esp_lcd_touch_handle_t touch;
static const st7701_lcd_init_cmd_t commands[] = {
#include "panel_commands.inc"
};

static esp_err_t start_rgb(void)
{
    // Keep the card deselected while the control bus sends panel commands.
    ESP_RETURN_ON_ERROR(gpio_set_level(NUROS_SD_CS, 1), tag, "SD deselect");
    ESP_RETURN_ON_ERROR(gpio_set_direction(NUROS_SD_CS, GPIO_MODE_OUTPUT), tag, "SD CS");
    spi_line_config_t lines = {.cs_gpio_num = NUROS_LCD_CS, .scl_gpio_num = NUROS_SPI_SCK,
                               .sda_gpio_num = NUROS_SPI_MOSI};
    esp_lcd_panel_io_3wire_spi_config_t bus = ST7701_PANEL_IO_3WIRE_SPI_CONFIG(lines, 0);
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_3wire_spi(&bus, &io), tag, "panel bus");
    esp_lcd_rgb_panel_config_t rgb = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        // Manufacturer-verified timing for the HSD040BPN1 panel (vendor demo):
        // 16 MHz gives ~56 Hz and keeps PSRAM bandwidth low while Wi-Fi runs.
        .timings = {.pclk_hz = 16000000, .h_res = 480, .v_res = 480,
                    .hsync_pulse_width = 8, .hsync_back_porch = 50, .hsync_front_porch = 10,
                    .vsync_pulse_width = 8, .vsync_back_porch = 20, .vsync_front_porch = 10},
        .data_width = 16, .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB565, .num_fbs = 1,
        .bounce_buffer_size_px = 480 * 10, .dma_burst_size = 64,
        .hsync_gpio_num = NUROS_HSYNC, .vsync_gpio_num = NUROS_VSYNC,
        .de_gpio_num = NUROS_DE, .pclk_gpio_num = NUROS_PCLK, .disp_gpio_num = GPIO_NUM_NC,
        .data_gpio_nums = NUROS_RGB_DATA, .flags.fb_in_psram = 1,
    };
    st7701_vendor_config_t vendor = {.init_cmds = commands,
        .init_cmds_size = sizeof(commands) / sizeof(commands[0]),
        .rgb_config = &rgb, .flags.enable_io_multiplex = 1};
    esp_lcd_panel_dev_config_t device = {.reset_gpio_num = -1, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 18, .vendor_config = &vendor};
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7701(io, &device, &panel), tag, "ST7701");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), tag, "RGB reset");
    return esp_lcd_panel_init(panel);
}

static esp_err_t start_touch_at(i2c_master_bus_handle_t bus, uint8_t address)
{
    esp_lcd_panel_io_i2c_config_t io_config = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    io_config.dev_addr = address;
    io_config.scl_speed_hz = 400000;
    io_config.transaction_timeout_ms = 25;
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &io_config, &io), tag, "touch IO");
    esp_lcd_touch_io_gt911_config_t gt911 = {.dev_addr = address};
    esp_lcd_touch_config_t config = {.x_max = 480, .y_max = 480, .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC, .driver_data = &gt911};
    esp_err_t err = esp_lcd_touch_new_i2c_gt911(io, &config, &touch);
    if (err != ESP_OK) esp_lcd_panel_io_del(io);
    return err;
}

static esp_err_t start_touch(void)
{
    i2c_master_bus_config_t config = {.i2c_port = I2C_NUM_0, .sda_io_num = NUROS_TOUCH_SDA,
        .scl_io_num = NUROS_TOUCH_SCL, .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = 1};
    i2c_master_bus_handle_t bus;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&config, &bus), tag, "touch bus");
    // Without reset and interrupt lines the GT911 address depends on the INT
    // level at power-up; try the primary address, then the alternate one.
    if (start_touch_at(bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS) == ESP_OK) return ESP_OK;
    return start_touch_at(bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP);
}

static void read_touch(lv_indev_t *input, lv_indev_data_t *data)
{
    (void)input;
    esp_lcd_touch_point_data_t point;
    uint8_t count = 0;
    data->state = LV_INDEV_STATE_RELEASED;
    if (esp_lcd_touch_read_data(touch) == ESP_OK &&
        esp_lcd_touch_get_data(touch, &point, &count, 1) == ESP_OK && count) {
        data->point.x = point.x;
        data->point.y = point.y;
        data->state = LV_INDEV_STATE_PRESSED;
    }
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    esp_err_t err = esp_lcd_panel_draw_bitmap(panel, area->x1, area->y1,
        area->x2 + 1, area->y2 + 1, pixels);
    if (err != ESP_OK) ESP_LOGE(tag, "RGB copy: %s", esp_err_to_name(err));
    lv_display_flush_ready(display);
}

static uint32_t milliseconds(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

esp_err_t board_display_start(void)
{
    ledc_timer_config_t timer = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 1000, .clk_cfg = LEDC_AUTO_CLK};
    ledc_channel_config_t light = {.gpio_num = NUROS_BACKLIGHT, .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0};
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), tag, "PWM");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&light), tag, "backlight");
    // The panel command interface bit-bangs the shared SCK and MOSI lines. The
    // ST7701 driver deletes it before returning (enable_io_multiplex), so the
    // lines pass to the SPI host only after a successful start.
    ESP_RETURN_ON_FALSE(board_spi_bus_take(portMAX_DELAY), ESP_ERR_INVALID_STATE, tag, "bus mutex");
    const esp_err_t rgb = start_rgb();
    if (rgb == ESP_OK) board_spi_bus_handoff();
    board_spi_bus_give();
    ESP_RETURN_ON_ERROR(rgb, tag, "display");
    lv_init();
    lv_tick_set_cb(milliseconds);
    lv_display_t *display = lv_display_create(480, 480);
    const size_t bytes = 480 * 32 * 2;
    void *buffer = heap_caps_aligned_alloc(64, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!display || !buffer) return ESP_ERR_NO_MEM;
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, buffer, NULL, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    if (start_touch() == ESP_OK) {
        lv_indev_t *input = lv_indev_create();
        if (!input) return ESP_ERR_NO_MEM;
        lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(input, read_touch);
    } else {
        ESP_LOGW(tag, "Touch unavailable");
    }
    board_brightness(75);
    return ESP_OK;
}

void board_brightness(unsigned percent)
{
    if (percent > 100) percent = 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, percent * 1023 / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}
