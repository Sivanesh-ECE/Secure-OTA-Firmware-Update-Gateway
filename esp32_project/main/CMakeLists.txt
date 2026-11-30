idf_component_register(
    SRCS "SecureOTA_ESP32.c" "ota_security.c" "ota_storage.c" "ota_service.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash bt app_update mbedtls
)
