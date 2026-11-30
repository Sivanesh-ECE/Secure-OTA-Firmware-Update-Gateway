#include "manifest_verify.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <zephyr/sys/printk.h>
#include <psa/crypto.h>

#include "ec_public_key.h"

static int hex2bin(const char *hex, uint8_t *bin, size_t max_bin_len)
{
    size_t hex_len = strlen(hex);
    if (hex_len % 2 != 0 || (hex_len / 2) > max_bin_len) {
        return -1;
    }
    for (size_t i = 0; i < hex_len / 2; i++) {
        char buf[3] = { hex[i * 2], hex[i * 2 + 1], 0 };
        bin[i] = (uint8_t)strtoul(buf, NULL, 16);
    }
    return (int)(hex_len / 2);
}

static const char *get_json_string_val(const char *json, const char *key, char *out, size_t max_len)
{
    char search_pattern[64];
    snprintf(search_pattern, sizeof(search_pattern), "\"%s\":", key);
    const char *pos = strstr(json, search_pattern);
    if (!pos) {
        return NULL;
    }
    pos += strlen(search_pattern);
    while (*pos == ' ' || *pos == '\t' || *pos == '\n' || *pos == '\r') pos++;

    if (*pos == '"') {
        pos++;
        const char *end = strchr(pos, '"');
        if (!end) return NULL;
        size_t len = end - pos;
        if (len >= max_len) len = max_len - 1;
        memcpy(out, pos, len);
        out[len] = '\0';
        return out;
    }
    return NULL;
}

static int get_json_int_val(const char *json, const char *key, uint32_t *out)
{
    char search_pattern[64];
    snprintf(search_pattern, sizeof(search_pattern), "\"%s\":", key);
    const char *pos = strstr(json, search_pattern);
    if (!pos) {
        return -1;
    }
    pos += strlen(search_pattern);
    while (*pos == ' ' || *pos == '\t' || *pos == '\n' || *pos == '\r') pos++;
    *out = (uint32_t)strtoul(pos, NULL, 10);
    return 0;
}

int manifest_parse_json(const char *json_str, parsed_manifest_t *manifest)
{
    if (!json_str || !manifest) {
        return -1;
    }

    memset(manifest, 0, sizeof(*manifest));

    /* Support V2.0 schema: target_id, app_version, security_version, image_size, image_sha256 */
    if (!get_json_string_val(json_str, "target_id", manifest->target, sizeof(manifest->target))) {
        /* Fallback to v1 "target" if present */
        if (!get_json_string_val(json_str, "target", manifest->target, sizeof(manifest->target))) {
            printk("[Manifest] Missing 'target_id' / 'target' field\n");
            return -1;
        }
    }

    if (get_json_int_val(json_str, "app_version", &manifest->version) != 0) {
        if (get_json_int_val(json_str, "version", &manifest->version) != 0) {
            printk("[Manifest] Missing 'app_version' field\n");
            return -1;
        }
    }

    if (get_json_int_val(json_str, "security_version", &manifest->security_version) != 0) {
        /* If missing in legacy manifest, default to app version */
        manifest->security_version = manifest->version;
    }

    get_json_string_val(json_str, "app_version_str", manifest->version_str, sizeof(manifest->version_str));

    if (get_json_int_val(json_str, "image_size", &manifest->size) != 0) {
        if (get_json_int_val(json_str, "size", &manifest->size) != 0) {
            printk("[Manifest] Missing 'image_size' field\n");
            return -1;
        }
    }

    if (manifest->size == 0 || manifest->size > 0x100000) {
        printk("[Manifest] Error: Invalid image_size %u bytes\n", (unsigned int)manifest->size);
        return -1;
    }

    if (!get_json_string_val(json_str, "image_sha256", manifest->sha256_hex, sizeof(manifest->sha256_hex))) {
        if (!get_json_string_val(json_str, "sha256", manifest->sha256_hex, sizeof(manifest->sha256_hex))) {
            printk("[Manifest] Missing 'image_sha256' field\n");
            return -1;
        }
    }

    if (hex2bin(manifest->sha256_hex, manifest->sha256_bin, sizeof(manifest->sha256_bin)) != 32) {
        printk("[Manifest] Invalid sha256 hex string\n");
        return -1;
    }

    if (!get_json_string_val(json_str, "download_url", manifest->download_url, sizeof(manifest->download_url))) {
        printk("[Manifest] Missing 'download_url' field\n");
        return -1;
    }

    get_json_string_val(json_str, "key_id", manifest->key_id, sizeof(manifest->key_id));

    if (!get_json_string_val(json_str, "canonical_str", manifest->canonical_str, sizeof(manifest->canonical_str))) {
        snprintf(manifest->canonical_str, sizeof(manifest->canonical_str),
                 "OTA_V2:%s:%u:%u:%u:%s:%s",
                 manifest->target, (unsigned int)manifest->version,
                 (unsigned int)manifest->security_version,
                 (unsigned int)manifest->size, manifest->sha256_hex,
                 manifest->key_id[0] ? manifest->key_id : RELEASE_KEY_ID);
    }

    if (!get_json_string_val(json_str, "signature_raw_hex", manifest->signature_raw_hex, sizeof(manifest->signature_raw_hex))) {
        if (!get_json_string_val(json_str, "signature_raw", manifest->signature_raw_hex, sizeof(manifest->signature_raw_hex))) {
            printk("[Manifest] Missing 'signature_raw_hex' field\n");
            return -1;
        }
    }

    int sig_len = hex2bin(manifest->signature_raw_hex, manifest->signature_raw, sizeof(manifest->signature_raw));
    if (sig_len != 64) {
        printk("[Manifest] Invalid raw signature length (%d != 64)\n", sig_len);
        return -1;
    }
    manifest->signature_raw_len = 64;

    printk("[Manifest V2] Parsed successfully: Target=%s, Ver=%u, SecVer=%u, Size=%u bytes\n",
           manifest->target, (unsigned int)manifest->version,
           (unsigned int)manifest->security_version, (unsigned int)manifest->size);
    return 0;
}

int manifest_verify_version_and_target(const parsed_manifest_t *manifest, uint32_t min_allowed_version)
{
    if (strcmp(manifest->target, "ESP32_DEVKIT_V1") != 0) {
        printk("[Manifest] Rejecting: Target '%s' != expected 'ESP32_DEVKIT_V1'\n", manifest->target);
        return -1;
    }

    if (manifest->security_version < min_allowed_version) {
        printk("[Manifest] Anti-rollback rejection: Security version %u < min allowed %u\n",
               (unsigned int)manifest->security_version, (unsigned int)min_allowed_version);
        return -2;
    }

    return 0;
}

int manifest_verify_signature(const parsed_manifest_t *manifest)
{
    psa_status_t status = psa_crypto_init();
    if (status != PSA_SUCCESS && status != PSA_ERROR_BAD_STATE) {
        printk("[Manifest] psa_crypto_init failed: %d\n", status);
        return -1;
    }

    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attributes, 256);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&attributes, PSA_ALG_ECDSA(PSA_ALG_SHA_256));

    psa_key_id_t key_id = 0;
    status = psa_import_key(&attributes,
                            GATEWAY_EC_PUBLIC_KEY_RAW,
                            sizeof(GATEWAY_EC_PUBLIC_KEY_RAW),
                            &key_id);

    if (status != PSA_SUCCESS) {
        printk("[Manifest] psa_import_key failed: %d\n", status);
        return -1;
    }

    status = psa_verify_message(key_id,
                                PSA_ALG_ECDSA(PSA_ALG_SHA_256),
                                (const uint8_t *)manifest->canonical_str,
                                strlen(manifest->canonical_str),
                                manifest->signature_raw,
                                manifest->signature_raw_len);

    psa_destroy_key(key_id);

    if (status != PSA_SUCCESS) {
        printk("[Manifest] ECDSA P-256 Signature verification FAILED! Code: %d\n", status);
        return -2;
    }

    printk("[Manifest] ECDSA P-256 Signature verification SUCCESSFUL (PSA Crypto)!\n");
    return 0;
}
