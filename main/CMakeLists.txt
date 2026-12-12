file(GLOB_RECURSE PIP_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.c")

idf_component_register(
    SRCS ${PIP_SRCS}
    INCLUDE_DIRS "." "os"
    PRIV_REQUIRES nvs_flash esp_wifi esp_netif esp_event bt esp_hid
                  esp_driver_gpio esp_driver_i2c esp_driver_usb_serial_jtag
                  esp_timer esp_app_format app_update
                  esp_http_client esp_http_server mbedtls json)

target_compile_definitions(${COMPONENT_LIB} PRIVATE LV_LVGL_H_INCLUDE_SIMPLE=1)
