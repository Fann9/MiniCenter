idf_component_register(SRCS "wifi_clock.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES bt_speaker esp_event esp_netif esp_wifi freertos heap)
