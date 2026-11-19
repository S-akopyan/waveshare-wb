#include "lcd_bsp.h"
#include "esp_lcd_sh8601.h"
#include "lcd_config.h"
#include "lcd_rotation.h"
#include "lcd_frame.h"
#include "overview_perf.h"
#include "esp_heap_caps.h"
#include "cst816.h"
#include "power_bsp.h"
static lv_timer_t *touch_timer;
static bool touch_down;
static SemaphoreHandle_t lcd_dma_ready = NULL;
static lv_color_t *lcd_frame = NULL;
static lv_color_t *lcd_spare_frame = NULL;
static lv_color_t *lcd_pending_frame = NULL;
static lv_color_t *lcd_dma_buffer = NULL;
static int frame_x1, frame_y1, frame_x2, frame_y2;
static uint32_t frame_started_us, frame_flushes;
static lcd_render_stats_t render_stats;
static bool lcd_publish_frame(esp_lcd_panel_handle_t panel);
static bool lcd_publish_pixels(esp_lcd_panel_handle_t panel, const lv_color_t *pixels, int x1, int y1, int x2, int y2);
static TaskHandle_t lcd_publisher;
static SemaphoreHandle_t lcd_publish_done;
static bool full_refresh_requested, async_refresh, async_success;
static const lv_color_t *overview_base;
static const int16_t *overview_left,*overview_right;
static uint32_t async_started_us, async_flush_count;
static int async_perf_index = -1;
static void lcd_publish_task(void *panel);
static SemaphoreHandle_t lvgl_mux = NULL; //mutex semaphores
#define LCD_HOST    SPI2_HOST

#define SH8601_ID 0x86
#define CO5300_ID 0xff



static esp_lcd_panel_io_handle_t amoled_panel_io_handle = NULL; 

static const sh8601_lcd_init_cmd_t lcd_init_cmds[] = 
{
  {0xF0, (uint8_t[]){0x28}, 1, 0},
  {0xF2, (uint8_t[]){0x28}, 1, 0},
  {0x73, (uint8_t[]){0xF0}, 1, 0},
  {0x7C, (uint8_t[]){0xD1}, 1, 0},
  {0x83, (uint8_t[]){0xE0}, 1, 0},
  {0x84, (uint8_t[]){0x61}, 1, 0},
  {0xF2, (uint8_t[]){0x82}, 1, 0},
  {0xF0, (uint8_t[]){0x00}, 1, 0},
  {0xF0, (uint8_t[]){0x01}, 1, 0},
  {0xF1, (uint8_t[]){0x01}, 1, 0},
  {0xB0, (uint8_t[]){0x56}, 1, 0},
  {0xB1, (uint8_t[]){0x4D}, 1, 0},
  {0xB2, (uint8_t[]){0x24}, 1, 0},
  {0xB4, (uint8_t[]){0x87}, 1, 0},
  {0xB5, (uint8_t[]){0x44}, 1, 0},
  {0xB6, (uint8_t[]){0x8B}, 1, 0},
  {0xB7, (uint8_t[]){0x40}, 1, 0},
  {0xB8, (uint8_t[]){0x86}, 1, 0},
  {0xBA, (uint8_t[]){0x00}, 1, 0},
  {0xBB, (uint8_t[]){0x08}, 1, 0},
  {0xBC, (uint8_t[]){0x08}, 1, 0},
  {0xBD, (uint8_t[]){0x00}, 1, 0},
  {0xC0, (uint8_t[]){0x80}, 1, 0},
  {0xC1, (uint8_t[]){0x10}, 1, 0},
  {0xC2, (uint8_t[]){0x37}, 1, 0},
  {0xC3, (uint8_t[]){0x80}, 1, 0},
  {0xC4, (uint8_t[]){0x10}, 1, 0},
  {0xC5, (uint8_t[]){0x37}, 1, 0},
  {0xC6, (uint8_t[]){0xA9}, 1, 0},
  {0xC7, (uint8_t[]){0x41}, 1, 0},
  {0xC8, (uint8_t[]){0x01}, 1, 0},
  {0xC9, (uint8_t[]){0xA9}, 1, 0},
  {0xCA, (uint8_t[]){0x41}, 1, 0},
  {0xCB, (uint8_t[]){0x01}, 1, 0},
  {0xD0, (uint8_t[]){0x91}, 1, 0},
  {0xD1, (uint8_t[]){0x68}, 1, 0},
  {0xD2, (uint8_t[]){0x68}, 1, 0},
  {0xF5, (uint8_t[]){0x00, 0xA5}, 2, 0},
  {0xDD, (uint8_t[]){0x4F}, 1, 0},
  {0xDE, (uint8_t[]){0x4F}, 1, 0},
  {0xF1, (uint8_t[]){0x10}, 1, 0},
  {0xF0, (uint8_t[]){0x00}, 1, 0},
  {0xF0, (uint8_t[]){0x02}, 1, 0},
  {0xE0, (uint8_t[]){0xF0, 0x0A, 0x10, 0x09, 0x09, 0x36, 0x35, 0x33, 0x4A, 0x29, 0x15, 0x15, 0x2E, 0x34}, 14, 0},
  {0xE1, (uint8_t[]){0xF0, 0x0A, 0x0F, 0x08, 0x08, 0x05, 0x34, 0x33, 0x4A, 0x39, 0x15, 0x15, 0x2D, 0x33}, 14, 0},
  {0xF0, (uint8_t[]){0x10}, 1, 0},
  {0xF3, (uint8_t[]){0x10}, 1, 0},
  {0xE0, (uint8_t[]){0x07}, 1, 0},
  {0xE1, (uint8_t[]){0x00}, 1, 0},
  {0xE2, (uint8_t[]){0x00}, 1, 0},
  {0xE3, (uint8_t[]){0x00}, 1, 0},
  {0xE4, (uint8_t[]){0xE0}, 1, 0},
  {0xE5, (uint8_t[]){0x06}, 1, 0},
  {0xE6, (uint8_t[]){0x21}, 1, 0},
  {0xE7, (uint8_t[]){0x01}, 1, 0},
  {0xE8, (uint8_t[]){0x05}, 1, 0},
  {0xE9, (uint8_t[]){0x02}, 1, 0},
  {0xEA, (uint8_t[]){0xDA}, 1, 0},
  {0xEB, (uint8_t[]){0x00}, 1, 0},
  {0xEC, (uint8_t[]){0x00}, 1, 0},
  {0xED, (uint8_t[]){0x0F}, 1, 0},
  {0xEE, (uint8_t[]){0x00}, 1, 0},
  {0xEF, (uint8_t[]){0x00}, 1, 0},
  {0xF8, (uint8_t[]){0x00}, 1, 0},
  {0xF9, (uint8_t[]){0x00}, 1, 0},
  {0xFA, (uint8_t[]){0x00}, 1, 0},
  {0xFB, (uint8_t[]){0x00}, 1, 0},
  {0xFC, (uint8_t[]){0x00}, 1, 0},
  {0xFD, (uint8_t[]){0x00}, 1, 0},
  {0xFE, (uint8_t[]){0x00}, 1, 0},
  {0xFF, (uint8_t[]){0x00}, 1, 0},
  {0x60, (uint8_t[]){0x40}, 1, 0},
  {0x61, (uint8_t[]){0x04}, 1, 0},
  {0x62, (uint8_t[]){0x00}, 1, 0},
  {0x63, (uint8_t[]){0x42}, 1, 0},
  {0x64, (uint8_t[]){0xD9}, 1, 0},
  {0x65, (uint8_t[]){0x00}, 1, 0},
  {0x66, (uint8_t[]){0x00}, 1, 0},
  {0x67, (uint8_t[]){0x00}, 1, 0},
  {0x68, (uint8_t[]){0x00}, 1, 0},
  {0x69, (uint8_t[]){0x00}, 1, 0},
  {0x6A, (uint8_t[]){0x00}, 1, 0},
  {0x6B, (uint8_t[]){0x00}, 1, 0},
  {0x70, (uint8_t[]){0x40}, 1, 0},
  {0x71, (uint8_t[]){0x03}, 1, 0},
  {0x72, (uint8_t[]){0x00}, 1, 0},
  {0x73, (uint8_t[]){0x42}, 1, 0},
  {0x74, (uint8_t[]){0xD8}, 1, 0},
  {0x75, (uint8_t[]){0x00}, 1, 0},
  {0x76, (uint8_t[]){0x00}, 1, 0},
  {0x77, (uint8_t[]){0x00}, 1, 0},
  {0x78, (uint8_t[]){0x00}, 1, 0},
  {0x79, (uint8_t[]){0x00}, 1, 0},
  {0x7A, (uint8_t[]){0x00}, 1, 0},
  {0x7B, (uint8_t[]){0x00}, 1, 0},
  {0x80, (uint8_t[]){0x48}, 1, 0},
  {0x81, (uint8_t[]){0x00}, 1, 0},
  {0x82, (uint8_t[]){0x06}, 1, 0},
  {0x83, (uint8_t[]){0x02}, 1, 0},
  {0x84, (uint8_t[]){0xD6}, 1, 0},
  {0x85, (uint8_t[]){0x04}, 1, 0},
  {0x86, (uint8_t[]){0x00}, 1, 0},
  {0x87, (uint8_t[]){0x00}, 1, 0},
  {0x88, (uint8_t[]){0x48}, 1, 0},
  {0x89, (uint8_t[]){0x00}, 1, 0},
  {0x8A, (uint8_t[]){0x08}, 1, 0},
  {0x8B, (uint8_t[]){0x02}, 1, 0},
  {0x8C, (uint8_t[]){0xD8}, 1, 0},
  {0x8D, (uint8_t[]){0x04}, 1, 0},
  {0x8E, (uint8_t[]){0x00}, 1, 0},
  {0x8F, (uint8_t[]){0x00}, 1, 0},
  {0x90, (uint8_t[]){0x48}, 1, 0},
  {0x91, (uint8_t[]){0x00}, 1, 0},
  {0x92, (uint8_t[]){0x0A}, 1, 0},
  {0x93, (uint8_t[]){0x02}, 1, 0},
  {0x94, (uint8_t[]){0xDA}, 1, 0},
  {0x95, (uint8_t[]){0x04}, 1, 0},
  {0x96, (uint8_t[]){0x00}, 1, 0},
  {0x97, (uint8_t[]){0x00}, 1, 0},
  {0x98, (uint8_t[]){0x48}, 1, 0},
  {0x99, (uint8_t[]){0x00}, 1, 0},
  {0x9A, (uint8_t[]){0x0C}, 1, 0},
  {0x9B, (uint8_t[]){0x02}, 1, 0},
  {0x9C, (uint8_t[]){0xDC}, 1, 0},
  {0x9D, (uint8_t[]){0x04}, 1, 0},
  {0x9E, (uint8_t[]){0x00}, 1, 0},
  {0x9F, (uint8_t[]){0x00}, 1, 0},
  {0xA0, (uint8_t[]){0x48}, 1, 0},
  {0xA1, (uint8_t[]){0x00}, 1, 0},
  {0xA2, (uint8_t[]){0x05}, 1, 0},
  {0xA3, (uint8_t[]){0x02}, 1, 0},
  {0xA4, (uint8_t[]){0xD5}, 1, 0},
  {0xA5, (uint8_t[]){0x04}, 1, 0},
  {0xA6, (uint8_t[]){0x00}, 1, 0},
  {0xA7, (uint8_t[]){0x00}, 1, 0},
  {0xA8, (uint8_t[]){0x48}, 1, 0},
  {0xA9, (uint8_t[]){0x00}, 1, 0},
  {0xAA, (uint8_t[]){0x07}, 1, 0},
  {0xAB, (uint8_t[]){0x02}, 1, 0},
  {0xAC, (uint8_t[]){0xD7}, 1, 0},
  {0xAD, (uint8_t[]){0x04}, 1, 0},
  {0xAE, (uint8_t[]){0x00}, 1, 0},
  {0xAF, (uint8_t[]){0x00}, 1, 0},
  {0xB0, (uint8_t[]){0x48}, 1, 0},
  {0xB1, (uint8_t[]){0x00}, 1, 0},
  {0xB2, (uint8_t[]){0x09}, 1, 0},
  {0xB3, (uint8_t[]){0x02}, 1, 0},
  {0xB4, (uint8_t[]){0xD9}, 1, 0},
  {0xB5, (uint8_t[]){0x04}, 1, 0},
  {0xB6, (uint8_t[]){0x00}, 1, 0},
  {0xB7, (uint8_t[]){0x00}, 1, 0},
  {0xB8, (uint8_t[]){0x48}, 1, 0},
  {0xB9, (uint8_t[]){0x00}, 1, 0},
  {0xBA, (uint8_t[]){0x0B}, 1, 0},
  {0xBB, (uint8_t[]){0x02}, 1, 0},
  {0xBC, (uint8_t[]){0xDB}, 1, 0},
  {0xBD, (uint8_t[]){0x04}, 1, 0},
  {0xBE, (uint8_t[]){0x00}, 1, 0},
  {0xBF, (uint8_t[]){0x00}, 1, 0},
  {0xC0, (uint8_t[]){0x10}, 1, 0},
  {0xC1, (uint8_t[]){0x47}, 1, 0},
  {0xC2, (uint8_t[]){0x56}, 1, 0},
  {0xC3, (uint8_t[]){0x65}, 1, 0},
  {0xC4, (uint8_t[]){0x74}, 1, 0},
  {0xC5, (uint8_t[]){0x88}, 1, 0},
  {0xC6, (uint8_t[]){0x99}, 1, 0},
  {0xC7, (uint8_t[]){0x01}, 1, 0},
  {0xC8, (uint8_t[]){0xBB}, 1, 0},
  {0xC9, (uint8_t[]){0xAA}, 1, 0},
  {0xD0, (uint8_t[]){0x10}, 1, 0},
  {0xD1, (uint8_t[]){0x47}, 1, 0},
  {0xD2, (uint8_t[]){0x56}, 1, 0},
  {0xD3, (uint8_t[]){0x65}, 1, 0},
  {0xD4, (uint8_t[]){0x74}, 1, 0},
  {0xD5, (uint8_t[]){0x88}, 1, 0},
  {0xD6, (uint8_t[]){0x99}, 1, 0},
  {0xD7, (uint8_t[]){0x01}, 1, 0},
  {0xD8, (uint8_t[]){0xBB}, 1, 0},
  {0xD9, (uint8_t[]){0xAA}, 1, 0},
  {0xF3, (uint8_t[]){0x01}, 1, 0},
  {0xF0, (uint8_t[]){0x00}, 1, 0},
  {0x21, (uint8_t[]){0x00}, 1, 0},
  {0x11, (uint8_t[]){0x00}, 1, 120},
  {LCD_CMD_DISPOFF, NULL, 0, 0},
  // Native panel addressing; MADCTL D7 is reserved on the SH8601.
  {0x36, (uint8_t[]){0x00}, 1, 0},
};

void lcd_lvgl_Init(void)
{
  static lv_disp_draw_buf_t disp_buf; // contains internal graphic buffer(s) called draw buffer(s)
  static lv_disp_drv_t disp_drv;      // contains callback functions

  const spi_bus_config_t buscfg = SH8601_PANEL_BUS_QSPI_CONFIG(EXAMPLE_PIN_NUM_LCD_PCLK,
                                                               EXAMPLE_PIN_NUM_LCD_DATA0,
                                                               EXAMPLE_PIN_NUM_LCD_DATA1,
                                                               EXAMPLE_PIN_NUM_LCD_DATA2,
                                                               EXAMPLE_PIN_NUM_LCD_DATA3,
                                                               EXAMPLE_LCD_H_RES * EXAMPLE_LCD_V_RES * LCD_BIT_PER_PIXEL / 8);
  ESP_ERROR_CHECK_WITHOUT_ABORT(spi_bus_initialize(LCD_HOST, &buscfg, SPI_DMA_CH_AUTO));
  esp_lcd_panel_io_handle_t io_handle = NULL;

  const esp_lcd_panel_io_spi_config_t io_config = SH8601_PANEL_IO_QSPI_CONFIG(EXAMPLE_PIN_NUM_LCD_CS,
                                                                              example_notify_lvgl_flush_ready,
                                                                              &disp_drv);

  sh8601_vendor_config_t vendor_config = 
  {
    .init_cmds = lcd_init_cmds,
    .init_cmds_size = sizeof(lcd_init_cmds) / sizeof(lcd_init_cmds[0]),
    .flags = 
    {
      .use_qspi_interface = 1,
    },
  };
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &io_handle));
  amoled_panel_io_handle = io_handle;
  esp_lcd_panel_handle_t panel_handle = NULL;
  const esp_lcd_panel_dev_config_t panel_config = 
  {
    .reset_gpio_num = EXAMPLE_PIN_NUM_LCD_RST,
    .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
    .bits_per_pixel = LCD_BIT_PER_PIXEL,
    .vendor_config = &vendor_config,
  };
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_lcd_new_panel_sh8601(io_handle, &panel_config, &panel_handle));
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_lcd_panel_reset(panel_handle));
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_lcd_panel_init(panel_handle));
  //ESP_ERROR_CHECK_WITHOUT_ABORT(esp_lcd_panel_disp_on_off(panel_handle, true));

  lv_init();
  // Whole images belong in PSRAM, never the limited internal DMA heap.
  lcd_frame = heap_caps_calloc(EXAMPLE_LCD_H_RES * EXAMPLE_LCD_V_RES,
                              sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  assert(lcd_frame);
  lcd_dma_ready = xSemaphoreCreateBinary();
  assert(lcd_dma_ready);
  xSemaphoreGive(lcd_dma_ready);
  lv_color_t *buf1 = heap_caps_malloc(EXAMPLE_LCD_H_RES * EXAMPLE_LVGL_BUF_HEIGHT * sizeof(lv_color_t), MALLOC_CAP_DMA);
  assert(buf1);
  lv_color_t *buf2 = heap_caps_malloc(EXAMPLE_LCD_H_RES * EXAMPLE_LVGL_BUF_HEIGHT * sizeof(lv_color_t), MALLOC_CAP_DMA);
  assert(buf2);
  // Keep the second existing allocation exclusively for DMA. Even on a DMA
  // timeout, LVGL may safely reuse buf1 without changing the in-flight source.
  lcd_dma_buffer = buf2;
  lcd_spare_frame = heap_caps_malloc(EXAMPLE_LCD_H_RES * EXAMPLE_LCD_V_RES * sizeof(lv_color_t),
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (lcd_spare_frame) {
    lcd_publish_done = xSemaphoreCreateBinary();
    if (!lcd_publish_done || xTaskCreatePinnedToCore(lcd_publish_task, "lcd-publish", 3072, panel_handle, 2, &lcd_publisher, 0) != pdPASS) {
      if (lcd_publish_done) vSemaphoreDelete(lcd_publish_done);
      heap_caps_free(lcd_spare_frame);
      lcd_spare_frame = NULL;
    }
  }
  lv_disp_draw_buf_init(&disp_buf, buf1, NULL, EXAMPLE_LCD_H_RES * EXAMPLE_LVGL_BUF_HEIGHT);
  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = EXAMPLE_LCD_H_RES;
  disp_drv.ver_res = EXAMPLE_LCD_V_RES;
  // LVGL 8 reverses each existing partial DMA buffer in place for 180 degrees.
  // It also maps native touch coordinates into the rotated UI automatically.
  disp_drv.sw_rotate = 1;
  disp_drv.rotated = LV_DISP_ROT_180;
  disp_drv.flush_cb = example_lvgl_flush_cb;
  disp_drv.rounder_cb = example_lvgl_rounder_cb;
  disp_drv.draw_buf = &disp_buf;
  disp_drv.user_data = panel_handle;
  lv_disp_t *disp = lv_disp_drv_register(&disp_drv);

  static lv_indev_drv_t indev_drv;    // Input device driver (Touch)
  lv_indev_drv_init(&indev_drv);
  indev_drv.type = LV_INDEV_TYPE_POINTER;
  indev_drv.disp = disp;
  indev_drv.read_cb = example_lvgl_touch_cb;
  lv_indev_drv_register(&indev_drv);
  touch_timer = indev_drv.read_timer;

  const esp_timer_create_args_t lvgl_tick_timer_args = 
  {
    .callback = &example_increase_lvgl_tick,
    .name = "lvgl_tick"
  };
  esp_timer_handle_t lvgl_tick_timer = NULL;
  ESP_ERROR_CHECK(esp_timer_create(&lvgl_tick_timer_args, &lvgl_tick_timer));
  ESP_ERROR_CHECK(esp_timer_start_periodic(lvgl_tick_timer, EXAMPLE_LVGL_TICK_PERIOD_MS * 1000));

  lvgl_mux = xSemaphoreCreateMutex(); //mutex semaphores
  assert(lvgl_mux);
  // All LVGL operations run in the Arduino loop, avoiding cross-task UI access.
  if (example_lvgl_lock(-1)) 
  {   
    // Companion UI is created by setup() after display initialization.      /* A widgets example */
    //lv_demo_music();        /* A modern, smartphone-like music player demo. */
    //lv_demo_stress();       /* A stress test for LVGL. */
    //lv_demo_benchmark();    /* A demo to measure the performance of LVGL or to compare different settings. */

    // Release the mutex
    example_lvgl_unlock();
  }
}

static bool example_lvgl_lock(int timeout_ms)
{
  assert(lvgl_mux && "bsp_display_start must be called first");

  const TickType_t timeout_ticks = (timeout_ms == -1) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
  return xSemaphoreTake(lvgl_mux, timeout_ticks) == pdTRUE;
}

static void example_lvgl_unlock(void)
{
  assert(lvgl_mux && "bsp_display_start must be called first");
  xSemaphoreGive(lvgl_mux);
}
static void example_lvgl_port_task(void *arg)
{
  uint32_t task_delay_ms = EXAMPLE_LVGL_TASK_MAX_DELAY_MS;
  for(;;)
  {
    if (example_lvgl_lock(-1))
    {
      task_delay_ms = lv_timer_handler();
      
      example_lvgl_unlock();
    }
    if (task_delay_ms > EXAMPLE_LVGL_TASK_MAX_DELAY_MS)
    {
      task_delay_ms = EXAMPLE_LVGL_TASK_MAX_DELAY_MS;
    }
    else if (task_delay_ms < EXAMPLE_LVGL_TASK_MIN_DELAY_MS)
    {
      task_delay_ms = EXAMPLE_LVGL_TASK_MIN_DELAY_MS;
    }
    vTaskDelay(pdMS_TO_TICKS(task_delay_ms));
  }
}
static void example_increase_lvgl_tick(void *arg)
{
  lv_tick_inc(EXAMPLE_LVGL_TICK_PERIOD_MS);
}
static bool example_notify_lvgl_flush_ready(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_io_event_data_t *edata, void *user_ctx)
{
  // Only the dedicated DMA buffer is released here, never LVGL's refresh.
  BaseType_t awakened = pdFALSE;
  xSemaphoreGiveFromISR(lcd_dma_ready, &awakened);
  return awakened == pdTRUE;
}

static bool lcd_publish_frame(esp_lcd_panel_handle_t panel)
{
  return lcd_publish_pixels(panel, lcd_frame, frame_x1, frame_y1, frame_x2, frame_y2);
}

static bool lcd_publish_pixels(esp_lcd_panel_handle_t panel, const lv_color_t *pixels, int x1, int y1, int x2, int y2)
{
  const int width = x2 - x1 + 1;
  const uint32_t started = (uint32_t)esp_timer_get_time();
  bool ok = true;
  // The official board schematic leaves LCD_TE unconnected. Staging removes
  // render gaps and publishes top-to-bottom, but cannot guarantee atomic scan.
  for (int y = y1; y <= y2;) {
    int rows = y2 - y + 1;
    if (rows > EXAMPLE_LVGL_BUF_HEIGHT) rows = EXAMPLE_LVGL_BUF_HEIGHT;
    // Never overwrite a source while DMA owns it, including after a timeout.
    if (xSemaphoreTake(lcd_dma_ready, pdMS_TO_TICKS(LCD_DMA_TIMEOUT_MS)) != pdTRUE) {
      ok = false;
      break;
    }
    for (int row = 0; row < rows; ++row) {
      memcpy(lcd_dma_buffer + row * width,
             pixels + (y + row) * EXAMPLE_LCD_H_RES + x1,
             width * sizeof(lv_color_t));
    }
    esp_err_t error = esp_lcd_panel_draw_bitmap(panel, x1, y, x2 + 1, y + rows, lcd_dma_buffer);
    if (error != ESP_OK) {
      // Submission failed: no color completion callback owns this token.
      xSemaphoreGive(lcd_dma_ready);
      ESP_LOGE("lcd", "frame DMA submit failed: %s", esp_err_to_name(error));
      ok = false;
      break;
    }
    render_stats.dmaTransfers++;
    y += rows;
  }
  if (ok) {
    if (xSemaphoreTake(lcd_dma_ready, pdMS_TO_TICKS(LCD_DMA_TIMEOUT_MS)) == pdTRUE)
      xSemaphoreGive(lcd_dma_ready);
    else ok = false;
  }
  render_stats.lastPublishUs = (uint32_t)esp_timer_get_time() - started;
  if (render_stats.lastPublishUs > render_stats.maxPublishUs)
    render_stats.maxPublishUs = render_stats.lastPublishUs;
  if (ok) render_stats.framePublishCount++;
  else render_stats.flushErrors++;
  return ok;
}

static void lcd_publish_task(void *panel)
{
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    async_success = lcd_publish_pixels(panel, lcd_pending_frame, 0, 0, EXAMPLE_LCD_H_RES - 1, EXAMPLE_LCD_V_RES - 1);
    if (async_perf_index >= 0) {
      OverviewPerfFrame *sample = &overviewPerfFrames[async_perf_index];
      sample->publishUs = render_stats.lastPublishUs;
      __atomic_store_n(&sample->completeUs, async_success ? (uint32_t)esp_timer_get_time() : 1, __ATOMIC_RELEASE);
    }
    if (async_success) {
      render_stats.lastFlushCount = async_flush_count;
      render_stats.lastFrameUs = (uint32_t)esp_timer_get_time() - async_started_us;
    }
    xSemaphoreGive(lcd_publish_done);
  }
}

static bool lcd_wait_for_publish(void)
{
  if (!lcd_pending_frame) return true;
  xSemaphoreTake(lcd_publish_done, portMAX_DELAY);
  lcd_spare_frame = lcd_pending_frame;
  lcd_pending_frame = NULL;
  return async_success;
}

void lcd_queue_full_refresh(bool enabled)
{
  overview_base = NULL;
  full_refresh_requested = enabled && lcd_publisher != NULL;
}

// The overview already composes its opaque background in screen coordinates.
bool lcd_queue_overview_base(const lv_color_t *pixels,const int16_t *left,const int16_t *right)
{
  if (!lcd_publisher || frame_flushes) return false;
  overview_base = pixels;
  overview_left = left;
  overview_right = right;
  full_refresh_requested = true;
  return true;
}

static __attribute__((optimize("O3"))) void stage_overview_base(void)
{
  // Both full-screen RGB565 buffers are word aligned. Reverse pixel pairs in
  // one pass to match the panel orientation used by LVGL's overlay flush.
  typedef uint32_t pixel_pair_t __attribute__((may_alias));
  const pixel_pair_t *src = (const pixel_pair_t *)overview_base;
  pixel_pair_t *end = (pixel_pair_t *)lcd_frame + EXAMPLE_LCD_H_RES * EXAMPLE_LCD_V_RES / 2;
  pixel_pair_t line[EXAMPLE_LCD_H_RES / 2];
  for (int y = 0; y < EXAMPLE_LCD_V_RES; ++y) {
    memset(line, 0, sizeof(line));
    const int first = overview_left[y] / 2;
    const int last = overview_right[y] < 0 ? -1 : overview_right[y] / 2;
    for (int x = first; x <= last; ++x) {
      uint32_t pair = src[x];
      line[EXAMPLE_LCD_H_RES / 2 - 1 - x] = (pair >> 16) | (pair << 16);
    }
    src += EXAMPLE_LCD_H_RES / 2;
    end -= EXAMPLE_LCD_H_RES / 2;
    memcpy(end, line, sizeof(line));
  }
  overview_base = NULL;
}

static void example_lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
  if (powerDisplaySleeping()) {
    frame_flushes = 0;
    overview_base = NULL;
    full_refresh_requested = false;
    lv_disp_flush_ready(drv);
    return;
  }
  if (frame_flushes == 0) {
    async_refresh = full_refresh_requested;
    full_refresh_requested = false;
    frame_started_us = (uint32_t)esp_timer_get_time();
    frame_x1 = area->x1; frame_x2 = area->x2;
    frame_y1 = area->y1; frame_y2 = area->y2;
    if (async_refresh && overview_base) {
      stage_overview_base();
      frame_x1 = frame_y1 = 0;
      frame_x2 = EXAMPLE_LCD_H_RES - 1;
      frame_y2 = EXAMPLE_LCD_V_RES - 1;
    }
    if (!async_refresh && lcd_pending_frame) {
      // A partial update needs the complete previous image behind its dirty rectangles.
      bool published = lcd_wait_for_publish();
      lv_color_t *empty = lcd_frame;
      lcd_frame = lcd_spare_frame;
      lcd_spare_frame = empty;
      if (!published) {
        frame_x1 = frame_y1 = 0;
        frame_x2 = EXAMPLE_LCD_H_RES - 1;
        frame_y2 = EXAMPLE_LCD_V_RES - 1;
      }
    }
  } else {
    if (area->x1 < frame_x1) frame_x1 = area->x1;
    if (area->x2 > frame_x2) frame_x2 = area->x2;
    if (area->y1 < frame_y1) frame_y1 = area->y1;
    if (area->y2 > frame_y2) frame_y2 = area->y2;
  }
  frame_flushes++;
  lcdFrameCopy((uint16_t *)lcd_frame, EXAMPLE_LCD_H_RES,
               area->x1, area->y1, area->x2, area->y2, (const uint16_t *)color_map);
  if (lv_disp_flush_is_last(drv)) {
    if (async_refresh && frame_x1 == 0 && frame_y1 == 0 &&
        frame_x2 == EXAMPLE_LCD_H_RES - 1 && frame_y2 == EXAMPLE_LCD_V_RES - 1) {
      uint32_t staged = (uint32_t)esp_timer_get_time();
      lcd_wait_for_publish();
      async_perf_index = overviewPerfCurrent;
      overviewPerfCurrent = -1;
      if (async_perf_index >= 0) {
        OverviewPerfFrame *sample = &overviewPerfFrames[async_perf_index];
        sample->composeUs = staged - frame_started_us;
        sample->waitUs = (uint32_t)esp_timer_get_time() - staged;
      }
      lcd_pending_frame = lcd_frame;
      lcd_frame = lcd_spare_frame;
      lcd_spare_frame = NULL;
      async_started_us = frame_started_us;
      async_flush_count = frame_flushes;
      frame_flushes = 0;
      xTaskNotifyGive(lcd_publisher);
      lv_disp_flush_ready(drv);
      return;
    }
    lcd_wait_for_publish();
    uint32_t sync_staged = (uint32_t)esp_timer_get_time();
    if (!lcd_publish_frame((esp_lcd_panel_handle_t)drv->user_data)) {
      // Retain the entire dirty union for the next refresh, so failed stripes
      // get repaired even when the next LVGL invalidation is a small region.
      lv_disp_flush_ready(drv);
      return;
    }
    if (frame_x1 == 0 && frame_y1 == 0 && frame_x2 == EXAMPLE_LCD_H_RES - 1 &&
        frame_y2 == EXAMPLE_LCD_V_RES - 1 && !render_stats.bootFrameReadyUs)
      render_stats.bootFrameReadyUs = (uint32_t)esp_timer_get_time();
    if (overviewPerfCurrent >= 0) {
      OverviewPerfFrame *sample = &overviewPerfFrames[overviewPerfCurrent];
      sample->composeUs = sync_staged - frame_started_us;
      sample->publishUs = render_stats.lastPublishUs;
      sample->completeUs = (uint32_t)esp_timer_get_time();
      overviewPerfCurrent = -1;
    }
    render_stats.lastFlushCount = frame_flushes;
    render_stats.lastFrameUs = (uint32_t)esp_timer_get_time() - frame_started_us;
    frame_flushes = 0;
  }
  // All input pixels have been copied, and DMA uses a separate allocation.
  lv_disp_flush_ready(drv);
}

lcd_render_stats_t lcd_render_stats(void)
{
  return render_stats;
}

void example_lvgl_rounder_cb(struct _lv_disp_drv_t *disp_drv, lv_area_t *area)
{
  uint16_t x1 = area->x1;
  uint16_t x2 = area->x2;

  uint16_t y1 = area->y1;
  uint16_t y2 = area->y2;

  // round the start of coordinate down to the nearest 2M number
  area->x1 = (x1 >> 1) << 1;
  area->y1 = (y1 >> 1) << 1;
  // round the end of coordinate up to the nearest 2N+1 number
  area->x2 = ((x2 >> 1) << 1) + 1;
  area->y2 = ((y2 >> 1) << 1) + 1;
}
// Sample a held finger before computing the next camera position. Keeping the
// timer registered preserves LVGL's normal first-contact and wake handling.
void lcd_poll_drag_touch(void)
{
  if (touch_down && touch_timer && lv_tick_elaps(touch_timer->last_run) >= 8 && !powerDisplaySleeping()) {
    lv_timer_reset(touch_timer);
    lv_indev_read_timer_cb(touch_timer);
  }
}
static void example_lvgl_touch_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
  uint16_t tp_x,tp_y;
  uint8_t win = getTouch(&tp_x,&tp_y);
  if (!powerTouchInput(win != 0)) { touch_down=false; data->state = LV_INDEV_STATE_RELEASED; return; }
  if (win)
  {
    touch_down=true;
    data->point.x = lcdTouchCoordinate(tp_x, EXAMPLE_LCD_H_RES);
    data->point.y = lcdTouchCoordinate(tp_y, EXAMPLE_LCD_V_RES);
    data->state = LV_INDEV_STATE_PRESSED;
    //ESP_LOGE("TP","(%d,%d)",data->point.x,data->point.y);
  }
  else
  {
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

uint16_t lcd_rotation_degrees(void)
{
  return LCD_ROTATION_DEGREES;
}

bool lcd_set_display_sleep(bool sleeping)
{
  if (lcd_pending_frame) {
    lcd_wait_for_publish();
    lv_color_t *empty = lcd_frame;
    lcd_frame = lcd_spare_frame;
    lcd_spare_frame = empty;
  }
  lv_disp_t *display = lv_disp_get_default();
  if (!display || !display->driver || !display->driver->user_data) return false;
  // SH8601 disp_on_off uses esp_lcd_panel_io_tx_param. The IDF contract
  // drains pending color DMA transactions before issuing this command.
  return esp_lcd_panel_disp_on_off((esp_lcd_panel_handle_t)display->driver->user_data, !sleeping) == ESP_OK;
}

bool lcd_reveal_boot_frame(void)
{
  if (render_stats.bootPanelOnUs) return true;
  if (!render_stats.bootFrameReadyUs) {
    // Force the first frame through the synchronous path so it has finished DMA before display-on.
    lcd_queue_full_refresh(false);
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(NULL);
  }
  if (!render_stats.bootFrameReadyUs || !lcd_set_display_sleep(false)) return false;
  render_stats.bootPanelOnUs = (uint32_t)esp_timer_get_time();
  return true;
}
