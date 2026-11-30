#ifndef MANIFEST_VERIFY_H
#define MANIFEST_VERIFY_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define MANIFEST_TARGET_LEN 32
#define MANIFEST_SHA256_HEX_LEN 65

typedef struct {
    char target[MANIFEST_TARGET_LEN];
    uint32_t version;
    uint32_t security_version;
    char version_str[16];
    uint32_t size;
    char sha256_hex[MANIFEST_SHA256_HEX_LEN];
    uint8_t sha256_bin[32];
    char download_url[128];
    char key_id[32];
    char canonical_str[256];
    char signature_raw_hex[130];
    uint8_t signature_raw[64];
    size_t signature_raw_len;
} parsed_manifest_t;

int manifest_parse_json(const char *json_str, parsed_manifest_t *manifest);
int manifest_verify_signature(const parsed_manifest_t *manifest);
int manifest_verify_version_and_target(const parsed_manifest_t *manifest, uint32_t min_allowed_version);

#endif /* MANIFEST_VERIFY_H */
