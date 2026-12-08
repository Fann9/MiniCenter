idf_component_register(SRCS "bt_speaker.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES bt freertos iis log nvs_flash)
