idf_component_register(SRCS "hello_world_main.c"
                       PRIV_REQUIRES aht20 bh1750 board_buttons bt_speaker esp_driver_i2c esp_driver_uart iis lcd_lyrics status_led wifi_clock
                       INCLUDE_DIRS "")
