// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      display.c
//      Purpose :   The HDMI display : MIPI DSI to the LT8912B bridge, 1280 x 720 60Hz.
//      Date :      11th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The DSI's DPI controller reads the frame buffer, in PSRAM, by DMA, continually. The
//      CPU writes it through the cache, so lines written must be flushed (DSPFlush) before
//      the DMA sees them.
//
//      Writing PSRAM through the cache is slow, so rows built by the emulator (DSPRowBuffer,
//      DSPRowOutput), in internal RAM, are copied to it by DMA, which doesn't use the CPU. Anything drawing straight to the frame buffer gets it from
//      DSPGetFrameBuffer(), which first waits for the rows queued to be done.
//
// *******************************************************************************************
// *******************************************************************************************

#ifndef RUNTIME                                                                     // The runtime has its own (render.c).

#include <string.h>
#include "display_module.h"
#include "display_module_local.h"
#include "esp_lcd_lt8912b.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_ldo_regulator.h"
#include "esp_cache.h"
#include "driver/i2c_master.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_async_memcpy.h"

static uint8_t *frameBuffer = NULL;

#define ROW_BUFFERS         (6)                                                     // Rows that can be waiting
#define ROW_BYTES           (DSP_STRIDE * 3)                                        // Up to 3 display lines each

static QueueHandle_t freeRows = NULL;                                               // Buffers free.
static async_memcpy_handle_t rowCopier = NULL;                                      // The DMA copying them.
static volatile int rowsWaiting = 0;                                                // Given out, and not yet copied.
static volatile bool cacheStale = false;                                            // The DMA has written since the
                                                                                    // cache was last invalidated.
static bool IRAM_ATTR _RowCopied(async_memcpy_handle_t mcp,async_memcpy_event_t *event,void *row) {
    BaseType_t woken = pdFALSE;
    xQueueSendFromISR(freeRows,&row,&woken);
    __atomic_sub_fetch(&rowsWaiting,1,__ATOMIC_SEQ_CST);
    return woken == pdTRUE;
}

static void _StartRowCopier(void) {
    async_memcpy_config_t config = ASYNC_MEMCPY_DEFAULT_CONFIG();
    config.backlog = ROW_BUFFERS;
    config.dma_burst_size = 64;
    if (esp_async_memcpy_install_gdma_axi(&config,&rowCopier) != ESP_OK) ERROR("Display DMA");
    freeRows = xQueueCreate(ROW_BUFFERS,sizeof(uint8_t *));
    for (int i = 0;i < ROW_BUFFERS;i++) {
        uint8_t *row = heap_caps_aligned_alloc(64,ROW_BYTES,MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
        if (row == NULL) ERROR("Display rows");
        xQueueSend(freeRows,&row,0);
    }
}

/**
 * @return     A row to build (DSP_STRIDE bytes, internal RAM), for DSPRowOutput() : waits
 *             for one to be free.
 */
uint8_t *DSPRowBuffer(void) {
    uint8_t *row;
    xQueueReceive(freeRows,&row,portMAX_DELAY);
    __atomic_add_fetch(&rowsWaiting,1,__ATOMIC_SEQ_CST);
    return row;
}

/**
 * @brief      Copy a row built (from DSPRowBuffer()) to the frame buffer, by DMA, which
 *             doesn't use the CPU or the cache. Whole lines are copied (they are then
 *             one block), so the row outside x..x+width is made black. The row is given
 *             back when the copy is done.
 *
 * @param      row    The row
 * @param[in]  x      The first byte (of DSP_STRIDE) of the picture
 * @param[in]  width  How many bytes
 * @param[in]  y      The first line it goes to
 * @param[in]  rows   How many lines (each the same, up to 3)
 */
void DSPRowOutput(uint8_t *row,int x,int width,int y,int rows) {
    if (x > 0) memset(row,0,x);
    if (x + width < DSP_STRIDE) memset(row + x + width,0,DSP_STRIDE - x - width);
    for (int r = 1;r < rows;r++) memcpy(row + r * DSP_STRIDE,row,DSP_STRIDE);
    cacheStale = true;
    esp_cache_msync(row,rows * DSP_STRIDE,ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    while (esp_async_memcpy(rowCopier,frameBuffer + y * DSP_STRIDE,row,rows * DSP_STRIDE,_RowCopied,row) != ESP_OK) {
        vTaskDelay(1);                                                              // (Busy : shouldn't be.)
    }
}

/**
 * @brief      Create an LT8912B register interface on the board's I2C bus.
 *
 * @param[in]  address  I2C address (the bridge has three : main, CEC/DSI, AVI)
 *
 * @return     The interface.
 */
static esp_lcd_panel_io_handle_t CreateIO(int address) {
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_i2c_config_t config = LT8912B_IO_CFG(LT8912B_I2C_HZ,address);
    if (esp_lcd_new_panel_io_i2c((i2c_master_bus_handle_t)COMGetI2CBus(),&config,&io) != ESP_OK) ERROR("LT8912B I2C");
    return io;
}

/**
 * @brief      Start the display : power the DSI PHY, set up the bus and the bridge, and
 *             clear the frame buffer.
 */
void DSPInitialise(void) {
    static bool isInitialised = false;                                              // Only initialise once.
    if (isInitialised) return;
    isInitialised = true;

    esp_ldo_channel_handle_t ldo = NULL;                                            // Power the DSI PHY.
    esp_ldo_channel_config_t ldoConfig = { .chan_id = DSI_PHY_LDO_CHANNEL,.voltage_mv = DSI_PHY_LDO_MV };
    if (esp_ldo_acquire_channel(&ldoConfig,&ldo) != ESP_OK) ERROR("DSI LDO");

    esp_lcd_dsi_bus_handle_t dsiBus = NULL;                                         // The DSI bus (and its PHY).
    esp_lcd_dsi_bus_config_t busConfig = {
        .bus_id = 0,
        .num_data_lanes = DSI_LANES,
        .phy_clk_src = 0,                                                           // Default.
        .lane_bit_rate_mbps = DSI_LANE_MBPS,
    };
    if (esp_lcd_new_dsi_bus(&busConfig,&dsiBus) != ESP_OK) ERROR("DSI bus");

    esp_lcd_panel_lt8912b_io_t io = {                                               // The bridge's registers.
        .main = CreateIO(LT8912B_IO_I2C_MAIN_ADDRESS),
        .cec_dsi = CreateIO(LT8912B_IO_I2C_CEC_ADDRESS),
        .avi = CreateIO(LT8912B_IO_I2C_AVI_ADDRESS),
    };

    esp_lcd_dpi_panel_config_t dpiConfig = LT8912B_1280x720_PANEL_60HZ_DPI_CONFIG_WITH_FBS(1);
    lt8912b_vendor_config_t vendorConfig = {
        .mipi_config = { .dsi_bus = dsiBus,.dpi_config = &dpiConfig,.lane_num = DSI_LANES },
        .video_timing = ESP_LCD_LT8912B_VIDEO_TIMING_1280x720_60Hz(),
    };
    esp_lcd_panel_dev_config_t panelConfig = {
        .bits_per_pixel = 24,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .reset_gpio_num = -1,
        .vendor_config = &vendorConfig,
    };
    esp_lcd_panel_handle_t panel = NULL;
    if (esp_lcd_new_panel_lt8912b(&io,&panelConfig,&panel) != ESP_OK) ERROR("LT8912B panel");
    if (esp_lcd_panel_reset(panel) != ESP_OK) ERROR("LT8912B reset");
    if (esp_lcd_panel_init(panel) != ESP_OK) ERROR("LT8912B init");

    void *fb = NULL;
    if (esp_lcd_dpi_panel_get_frame_buffer(panel,1,&fb) != ESP_OK) ERROR("Frame buffer");
    frameBuffer = (uint8_t *)fb;
    memset(frameBuffer,0,DSP_STRIDE * DSP_HEIGHT);
    DSPFlush(0,DSP_HEIGHT);
    _StartRowCopier();
}

/**
 * @return     The frame buffer : DSP_HEIGHT lines of DSP_STRIDE bytes, 3 bytes a pixel
 *             (blue, green, red).
 */
uint8_t *DSPGetFrameBuffer(void) {
    COMFinishWorker();                                                              // (It draws the Mindset's picture.)
    while (__atomic_load_n(&rowsWaiting,__ATOMIC_SEQ_CST) != 0) vTaskDelay(1);        // Rows first : they would draw over.
    if (cacheStale) {                                                               // The DMA wrote : what the cache has
        cacheStale = false;                                                         // of it is old.
        esp_cache_msync(frameBuffer,DSP_STRIDE * DSP_HEIGHT,ESP_CACHE_MSYNC_FLAG_DIR_M2C);
    }
    return frameBuffer;
}

/**
 * @brief      Write lines from the cache to the frame buffer, so that they are shown.
 *
 * @param[in]  y      First line
 * @param[in]  lines  Number of lines
 */
void DSPFlush(int y,int lines) {
    if (y < 0) { lines += y;y = 0; }
    if (y + lines > DSP_HEIGHT) lines = DSP_HEIGHT - y;
    if (lines <= 0 || frameBuffer == NULL) return;
    esp_cache_msync(frameBuffer + y * DSP_STRIDE,lines * DSP_STRIDE,
                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

#endif
