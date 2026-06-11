idf_component_register(
    SRCS "openai_client.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_http_client
        esp_tls
        cjson
        wifi_manager
        esp_log
)
