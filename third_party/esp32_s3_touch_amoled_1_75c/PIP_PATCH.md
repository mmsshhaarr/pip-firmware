# Local copy of the Waveshare BSP

Source: https://github.com/waveshareteam/Waveshare-ESP32-components, `bsp/esp32_s3_touch_amoled_1_75c` (v3.0.1, Apache-2.0).

One change in `esp32_s3_touch_amoled_1_75c.c`: `io_config.flags.psram_dma_direct = 1`.
The LCD SPI DMA reads the LVGL draw buffers straight from PSRAM. Without it the SPI driver
allocates a ~46 KB internal-RAM bounce buffer for every flush, which fails once Bluetooth is
running (`setup_dma_priv_buffer: Failed to allocate priv TX buffer`), so the screen froze.
