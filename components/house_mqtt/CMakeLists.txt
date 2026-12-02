idf_component_register(SRCS "house_mqtt.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_event esp_netif esp_wifi freertos lwip nvs_flash status_led)
