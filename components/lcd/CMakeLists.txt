idf_component_register(SRCS "lcd_environment.c" "lcd_weather_page.c" "lcd_weather_temperature_font.c"
                            "lcd_animation_page.c" "lcd_volume_page.c" "lcd_playback_page.c" "lcd_audio_font.c"
                            "lcd_control_page.c" "lcd_control_font.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_lcd esp_partition esp_timer esptool_py freertos heap iis motor status_led weather
                       EMBED_FILES "dashboard.rgb565" "weather_background.rgb565" "weather_conditions.rgb565"
                                   "weather_temperature_glyphs.bin" "animation_caption.rgb565" "startup_logo.rgb565"
                                   "control_glyphs.bin")

set(animation_file "${CMAKE_CURRENT_BINARY_DIR}/lcd_animation.gif")
configure_file("lcd_animation.gif" "${animation_file}" COPYONLY)
file(SIZE "${animation_file}" animation_bytes)
partition_table_get_partition_info(animation_capacity "--partition-name lcd_anim" "size")
if(NOT animation_capacity OR animation_bytes GREATER animation_capacity)
    message(FATAL_ERROR "lcd_animation.gif requires an lcd_anim partition of at least ${animation_bytes} bytes")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE LCD_ANIMATION_BYTES=${animation_bytes})
esptool_py_flash_to_partition(flash "lcd_anim" "${animation_file}")
