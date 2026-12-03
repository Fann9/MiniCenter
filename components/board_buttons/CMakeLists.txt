idf_component_register(SRCS "board_buttons.c" "vendor/multibutton/multi_button.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "vendor/multibutton"
                       PRIV_REQUIRES esp_driver_gpio esp_timer freertos)
