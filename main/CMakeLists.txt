idf_component_register(SRCS "hello_world_main.c"
                       PRIV_REQUIRES aht20 bh1750 ble esp_driver_i2c esp_driver_uart house_mqtt lcd status_led
                       INCLUDE_DIRS "")
