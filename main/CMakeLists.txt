idf_component_register(SRCS "hello_world_main.c"
                       PRIV_REQUIRES aht20 bh1750 esp_driver_i2c esp_driver_uart house_mqtt status_led
                       INCLUDE_DIRS "")
