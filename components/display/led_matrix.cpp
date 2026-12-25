#include "led_matrix.h"

#include "esp_err.h"
#include "soc/soc_caps.h"

void LedMatrix::init() {
    led_strip_config_t strip_config = {
        .strip_gpio_num = kLedPin_,
        .max_leds = Frame::kLedCount,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_RGB,
        .flags = { .invert_out = false },
    };
    led_strip_rmt_config_t rmt_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
        .mem_block_symbols = 256,
        .flags = {
#if SOC_RMT_SUPPORT_DMA
            .with_dma = true,
#else
            .with_dma = false,
#endif
        },
    };
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led_strip_));
    ESP_ERROR_CHECK(led_strip_clear(led_strip_));
    shown_ = Frame {};
}

void LedMatrix::show(const Frame& frame) {
    if (led_strip_ == nullptr) return;

    bool changed = false;
    for (uint8_t i = 0; i < Frame::kLedCount; i++) {
        const Rgb& color = frame.px[i];
        if (color == shown_.px[i]) continue;
        ESP_ERROR_CHECK(led_strip_set_pixel(led_strip_, i, color.r, color.g, color.b));
        shown_.px[i] = color;
        changed = true;
    }
    if (changed) {
        ESP_ERROR_CHECK(led_strip_refresh(led_strip_));
    }
}
