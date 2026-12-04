idf_component_register(SRCS "lcd_environment.c" "lcd_weather_page.c" "lcd_weather_temperature_font.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_lcd esp_timer freertos heap weather
                       EMBED_FILES "dashboard.rgb565" "weather_background.rgb565" "weather_conditions.rgb565"
                                   "weather_temperature_glyphs.bin")
