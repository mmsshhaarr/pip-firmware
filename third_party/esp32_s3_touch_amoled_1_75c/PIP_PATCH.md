# Local copy of the Waveshare BSP

Source: https://github.com/waveshareteam/Waveshare-ESP32-components, `bsp/esp32_s3_touch_amoled_1_75c` (v3.0.1, Apache-2.0).

One change in `esp32_s3_touch_amoled_1_75c.c`: the SPI bus `max_transfer_sz` is 8 display lines instead of the whole screen.
The LVGL draw buffers are in PSRAM, so the SPI driver copies every transfer into an internal-RAM bounce buffer.
With one ~46 KB transfer per flush that allocation failed once Bluetooth was running (`Failed to allocate priv TX buffer`)
and the screen froze. Now esp_lcd splits a flush into ~7.5 KB chunks (CS kept active between them).
Together with `CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH=2` at most two chunks (~15 KB) are held at once.

Do NOT use `io_config.flags.psram_dma_direct`: tried in v0.6.1, the screen showed garbage on the real watch.
