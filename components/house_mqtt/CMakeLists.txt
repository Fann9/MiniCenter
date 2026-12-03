idf_component_register(SRCS "house_mqtt.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES ble esp_event esp_netif esp_timer esp_wifi freertos lwip nvs_flash status_led)

# Reconfigure when a local credentials file is added to an existing checkout.
file(GLOB local_config CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/mqtt_local_config.h")
if(local_config)
    set_property(SOURCE house_mqtt.c APPEND PROPERTY OBJECT_DEPENDS "${local_config}")
endif()
