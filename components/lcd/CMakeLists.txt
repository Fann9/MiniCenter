idf_component_register(SRCS "lcd_environment.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_lcd esp_timer freertos heap
                       EMBED_FILES "dashboard.rgb565")
