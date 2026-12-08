idf_component_register(SRCS "iis_voice.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_driver_i2s esp_ringbuf freertos spiffs)

spiffs_create_partition_image(voice "${CMAKE_CURRENT_LIST_DIR}/voice" FLASH_IN_PROJECT)
