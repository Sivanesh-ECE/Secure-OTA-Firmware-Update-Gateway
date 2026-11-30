#include "ota_security.h"
#include <string.h>
#include <stdio.h>
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_mac.h"
#include "mbedtls/md.h"
#include "mbedtls/bignum.h"
#include "mbedtls/error.h"

static const char *TAG = "OTA_SECURITY";
static uint32_t s_min_allowed_sec_version = CURRENT_SECURITY_VERSION;

/* Default pre-shared device root key for demonstration mutual authentication */
static const uint8_t s_device_root_key[32] = {
    0x4f, 0x74, 0x61, 0x53, 0x65, 0x63, 0x75, 0x72,
    0x65, 0x47, 0x61, 0x74, 0x65, 0x77, 0x61, 0x79,
    0x56, 0x32, 0x4b, 0x65, 0x79, 0x32, 0x30, 0x32,
    0x36, 0x53, 0x65, 0x63, 0x75, 0x72, 0x69, 0x74
};

esp_err_t ota_security_init(void)
{
    nvs_handle_t nvs_h;
    esp_err_t err = nvs_open("ota_sec", NVS_READWRITE, &nvs_h);
    if (err == ESP_OK) {
        uint32_t saved_sec_ver = 0;
        if (nvs_get_u32(nvs_h, "min_sec_ver", &saved_sec_ver) == ESP_OK) {
            if (saved_sec_ver > s_min_allowed_sec_version) {
                s_min_allowed_sec_version = saved_sec_ver;
            }
        }
        nvs_close(nvs_h);
    }
    ESP_LOGI(TAG, "OTA Security Initialized: App Ver=%d, Min Security Version=%lu",
             CURRENT_FIRMWARE_VERSION, (unsigned long)s_min_allowed_sec_version);
    return ESP_OK;
}

uint32_t ota_security_get_min_security_version(void)
{
    return s_min_allowed_sec_version;
}

esp_err_t ota_security_set_min_security_version(uint32_t version)
{
    if (version < s_min_allowed_sec_version) {
        return ESP_ERR_INVALID_ARG;
    }
    s_min_allowed_sec_version = version;
    nvs_handle_t nvs_h;
    if (nvs_open("ota_sec", NVS_READWRITE, &nvs_h) == ESP_OK) {
        nvs_set_u32(nvs_h, "min_sec_ver", version);
        nvs_commit(nvs_h);
        nvs_close(nvs_h);
    }
    ESP_LOGI(TAG, "Committed new persistent min security version: %lu", (unsigned long)version);
    return ESP_OK;
}

esp_err_t ota_security_generate_auth_response(const uint8_t *nonce, ota_auth_response_t *resp)
{
    if (!nonce || !resp) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(resp, 0, sizeof(*resp));
    resp->status = OTA_STATUS_OK;
    snprintf(resp->device_id, sizeof(resp->device_id), "%s", TARGET_DEVICE_ID);
    resp->current_security_version = s_min_allowed_sec_version;
    resp->current_app_version = CURRENT_FIRMWARE_VERSION;

    /* Compute HMAC-SHA256(nonce, s_device_root_key) */
    const mbedtls_md_info_t *md_info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    int ret = mbedtls_md_hmac(md_info, s_device_root_key, sizeof(s_device_root_key),
                              nonce, OTA_NONCE_LEN, resp->device_auth_tag);
    if (ret != 0) {
        ESP_LOGE(TAG, "mbedtls_md_hmac failed: -0x%04x", -ret);
        resp->status = OTA_STATUS_ERR_AUTH_FAIL;
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Generated device authentication response for challenge nonce.");
    return ESP_OK;
}

static esp_err_t verify_target_signature(const ota_cmd_start_v2_t *start_cmd)
{
    char sha256_hex[65];
    for (int i = 0; i < 32; i++) {
        sprintf(&sha256_hex[i * 2], "%02x", start_cmd->sha256[i]);
    }
    sha256_hex[64] = '\0';

    char canonical[256];
    snprintf(canonical, sizeof(canonical), "OTA_V2:%.16s:%lu:%lu:%lu:%s:%s",
             start_cmd->target_id,
             (unsigned long)start_cmd->version,
             (unsigned long)start_cmd->security_version,
             (unsigned long)start_cmd->image_size,
             sha256_hex,
             TARGET_TRUSTED_KEY_ID);

    ESP_LOGI(TAG, "Verifying Canonical Payload: %s", canonical);

    /* 1. Compute SHA-256 of canonical string */
    uint8_t digest[32];
    mbedtls_sha256((const unsigned char *)canonical, strlen(canonical), digest, 0);

    /* 2. Load Public Key (raw SEC1 uncompressed format: 0x04 || X || Y) */
    mbedtls_ecp_group grp;
    mbedtls_ecp_point Q;
    mbedtls_mpi r, s;

    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&Q);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);

    int ret = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (ret != 0) {
        ESP_LOGE(TAG, "mbedtls_ecp_group_load failed: -0x%04x", -ret);
        return ESP_FAIL;
    }

    ret = mbedtls_ecp_point_read_binary(&grp, &Q, TARGET_EC_PUBLIC_KEY_RAW, sizeof(TARGET_EC_PUBLIC_KEY_RAW));
    if (ret != 0) {
        ESP_LOGE(TAG, "mbedtls_ecp_point_read_binary failed: -0x%04x", -ret);
        mbedtls_ecp_group_free(&grp);
        mbedtls_ecp_point_free(&Q);
        return ESP_FAIL;
    }

    /* Read raw r and s (32 bytes each) */
    ret = mbedtls_mpi_read_binary(&r, start_cmd->signature, 32);
    if (ret == 0) {
        ret = mbedtls_mpi_read_binary(&s, start_cmd->signature + 32, 32);
    }
    if (ret != 0) {
        ESP_LOGE(TAG, "mbedtls_mpi_read_binary for (r,s) failed: -0x%04x", -ret);
        mbedtls_ecp_group_free(&grp);
        mbedtls_ecp_point_free(&Q);
        mbedtls_mpi_free(&r);
        mbedtls_mpi_free(&s);
        return ESP_FAIL;
    }

    /* Verify ECDSA signature */
    ret = mbedtls_ecdsa_verify(&grp, digest, sizeof(digest), &Q, &r, &s);

    mbedtls_ecp_group_free(&grp);
    mbedtls_ecp_point_free(&Q);
    mbedtls_mpi_free(&r);
    mbedtls_mpi_free(&s);

    if (ret != 0) {
        ESP_LOGE(TAG, "Target ECDSA P-256 verification FAILED: -0x%04x", -ret);
        return ESP_ERR_INVALID_CRC;
    }

    ESP_LOGI(TAG, "Target ECDSA P-256 Signature verification SUCCESSFUL!");
    return ESP_OK;
}

esp_err_t ota_security_validate_start_v2(ota_security_ctx_t *ctx, const ota_cmd_start_v2_t *start_cmd)
{
    if (!ctx || !start_cmd) {
        return ESP_ERR_INVALID_ARG;
    }

    if (start_cmd->protocol_version != OTA_PROTOCOL_VERSION_V2) {
        ESP_LOGE(TAG, "Protocol version mismatch: expected %d, got %d",
                 OTA_PROTOCOL_VERSION_V2, start_cmd->protocol_version);
        return ESP_ERR_INVALID_VERSION;
    }

    if (strncmp(start_cmd->target_id, TARGET_DEVICE_ID, OTA_TARGET_ID_LEN) != 0) {
        ESP_LOGE(TAG, "Target hardware mismatch: expected '%s', got '%.16s'",
                 TARGET_DEVICE_ID, start_cmd->target_id);
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (start_cmd->security_version < s_min_allowed_sec_version) {
        ESP_LOGE(TAG, "Anti-rollback rejection: incoming sec ver %lu < min allowed %lu",
                 (unsigned long)start_cmd->security_version, (unsigned long)s_min_allowed_sec_version);
        return ESP_ERR_INVALID_VERSION;
    }

    if (start_cmd->image_size == 0 || start_cmd->image_size > 0x100000) {
        ESP_LOGE(TAG, "Invalid image size: %lu bytes", (unsigned long)start_cmd->image_size);
        return ESP_ERR_INVALID_SIZE;
    }

    /* INDEPENDENT TARGET VERIFICATION OF RELEASE SIGNATURE */
    esp_err_t sig_err = verify_target_signature(start_cmd);
    if (sig_err != ESP_OK) {
        ESP_LOGE(TAG, "Release authenticity verification failed! Rejecting update.");
        return ESP_ERR_INVALID_CRC;
    }

    memset(ctx, 0, sizeof(*ctx));
    mbedtls_sha256_init(&ctx->sha_ctx);
    mbedtls_sha256_starts(&ctx->sha_ctx, 0);

    memcpy(ctx->expected_sha256, start_cmd->sha256, OTA_SHA256_LEN);
    memcpy(ctx->signature, start_cmd->signature, OTA_SIGNATURE_RAW_LEN);
    ctx->expected_size = start_cmd->image_size;
    ctx->target_version = start_cmd->version;
    ctx->target_security_version = start_cmd->security_version;
    strncpy(ctx->target_id, start_cmd->target_id, sizeof(ctx->target_id) - 1);
    ctx->session_authenticated = true;
    ctx->signature_verified = true;

    ESP_LOGI(TAG, "Start command validated: AppVer=%lu, SecVer=%lu, Size=%lu bytes",
             (unsigned long)start_cmd->version,
             (unsigned long)start_cmd->security_version,
             (unsigned long)start_cmd->image_size);

    return ESP_OK;
}

esp_err_t ota_security_update_hash(ota_security_ctx_t *ctx, const uint8_t *data, size_t len)
{
    if (!ctx || !ctx->session_authenticated) {
        return ESP_ERR_INVALID_STATE;
    }
    mbedtls_sha256_update(&ctx->sha_ctx, data, len);
    return ESP_OK;
}

esp_err_t ota_security_verify_final_v2(ota_security_ctx_t *ctx, const uint8_t *received_sha256)
{
    if (!ctx || !ctx->session_authenticated || !ctx->signature_verified) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t calculated_sha256[OTA_SHA256_LEN];
    mbedtls_sha256_finish(&ctx->sha_ctx, calculated_sha256);
    mbedtls_sha256_free(&ctx->sha_ctx);

    if (memcmp(calculated_sha256, ctx->expected_sha256, OTA_SHA256_LEN) != 0) {
        ESP_LOGE(TAG, "SHA-256 mismatch against authenticated release digest!");
        return ESP_ERR_INVALID_CRC;
    }

    if (received_sha256 && memcmp(calculated_sha256, received_sha256, OTA_SHA256_LEN) != 0) {
        ESP_LOGE(TAG, "SHA-256 mismatch against finish command digest!");
        return ESP_ERR_INVALID_CRC;
    }

    ESP_LOGI(TAG, "Final firmware streaming SHA-256 integrity check PASSED!");
    return ESP_OK;
}
