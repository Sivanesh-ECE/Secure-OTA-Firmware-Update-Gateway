#ifndef OTA_SECURITY_H
#define OTA_SECURITY_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "mbedtls/sha256.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/pk.h"
#include "ota_protocol.h"
#include "target_ec_public_key.h"

#define CURRENT_FIRMWARE_VERSION 1
#define CURRENT_SECURITY_VERSION 1
#define TARGET_DEVICE_ID         "ESP32_DEVKIT_V1"

typedef struct {
    mbedtls_sha256_context sha_ctx;
    uint8_t expected_sha256[OTA_SHA256_LEN];
    uint8_t signature[OTA_SIGNATURE_RAW_LEN];
    uint32_t expected_size;
    uint32_t target_version;
    uint32_t target_security_version;
    char target_id[OTA_TARGET_ID_LEN];
    bool session_authenticated;
    bool signature_verified;
} ota_security_ctx_t;

esp_err_t ota_security_init(void);
uint32_t ota_security_get_min_security_version(void);
esp_err_t ota_security_set_min_security_version(uint32_t version);

/* Mutual Device Authentication Handshake */
esp_err_t ota_security_generate_auth_response(const uint8_t *nonce, ota_auth_response_t *resp);

/* Release Signature & Anti-Rollback Verification */
esp_err_t ota_security_validate_start_v2(ota_security_ctx_t *ctx, const ota_cmd_start_v2_t *start_cmd);
esp_err_t ota_security_update_hash(ota_security_ctx_t *ctx, const uint8_t *data, size_t len);
esp_err_t ota_security_verify_final_v2(ota_security_ctx_t *ctx, const uint8_t *received_sha256);

#endif /* OTA_SECURITY_H */
