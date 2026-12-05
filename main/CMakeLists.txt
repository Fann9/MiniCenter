idf_component_register(SRCS "hello_world_main.c"
                       PRIV_REQUIRES aht20 bh1750 board_buttons esp_driver_i2c esp_driver_uart house_mqtt iis lcd motor status_led weather
                       INCLUDE_DIRS "")
