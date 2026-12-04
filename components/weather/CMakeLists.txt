idf_component_register(SRCS "weather.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_http_client esp_netif espressif__cjson freertos mbedtls)

file(GLOB local_config CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/weather_local_config.h")
if(local_config)
    set_property(SOURCE weather.c APPEND PROPERTY OBJECT_DEPENDS "${local_config}")
endif()
