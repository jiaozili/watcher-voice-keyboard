# Copyright (c) 2026 CodeCraft AI Hardware contributors.
# SPDX-License-Identifier: Apache-2.0
# Native composition for this example; no implicit all-peripheral fallback.
set(CODECRAFT_BSP_SOURCES
    "src/bsp_display.c"
    "src/bsp_io_expander.c"
    "src/bsp_touch.c"
    "src/bsp_audio.c"
    "src/bsp_knob.c"
)
set(CODECRAFT_BSP_REQUIRES codecraft_config
    esp_driver_i2c
    esp_codec_dev
    esp_driver_i2s
    esp_driver_pcnt
    esp_driver_ledc
    esp_lcd
    esp_lcd_spd2010
    esp_lcd_touch
    esp_lcd_touch_spd2010
    freertos
    log
)

