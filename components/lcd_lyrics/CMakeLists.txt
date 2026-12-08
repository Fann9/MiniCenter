idf_component_register(SRCS "lcd_lyrics.c" "lcd_lyrics_font.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES bt_speaker esp_lcd esp_timer freertos heap iis
                       EMBED_FILES "lyrics_font_map.bin" "lyrics_font_index.bin" "lyrics_font_pixels.bin")
