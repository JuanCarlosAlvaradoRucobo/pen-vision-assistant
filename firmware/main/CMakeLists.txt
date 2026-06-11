idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES
        camera
        oled
        wifi_manager
        openai_client
        nvs_flash
        esp_wifi
        esp_event
        esp_netif
        freertos
)
