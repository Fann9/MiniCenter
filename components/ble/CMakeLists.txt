idf_component_register(SRCS "ble_test.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_driver_gpio esp_driver_uart freertos)
