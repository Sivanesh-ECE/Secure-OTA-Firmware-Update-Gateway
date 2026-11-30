#ifndef OTA_PROTOCOL_V2_H
#define OTA_PROTOCOL_V2_H

#include <stdint.h>
#include <stdbool.h>

#define OTA_PROTOCOL_VERSION_V2       0x02

/*
 * 128-bit UUIDs for Custom BLE OTA Service V2 (RFC 4122 compliant)
 * Base: 5c34xxxx-8d2b-4d92-99e2-9b2f3d6411a0
 */
#define OTA_SERVICE_UUID_128 \
    0xa0, 0x11, 0x64, 0x3d, 0x2f, 0x9b, 0xe2, 0x99, \
    0x92, 0x4d, 0x2b, 0x8d, 0x01, 0x00, 0x34, 0x5c

#define OTA_CONTROL_UUID_128 \
    0xa0, 0x11, 0x64, 0x3d, 0x2f, 0x9b, 0xe2, 0x99, \
    0x92, 0x4d, 0x2b, 0x8d, 0x02, 0x00, 0x34, 0x5c

#define OTA_DATA_UUID_128 \
    0xa0, 0x11, 0x64, 0x3d, 0x2f, 0x9b, 0xe2, 0x99, \
    0x92, 0x4d, 0x2b, 0x8d, 0x03, 0x00, 0x34, 0x5c

#define OTA_STATUS_UUID_128 \
    0xa0, 0x11, 0x64, 0x3d, 0x2f, 0x9b, 0xe2, 0x99, \
    0x92, 0x4d, 0x2b, 0x8d, 0x04, 0x00, 0x34, 0x5c

#define OTA_AUTH_UUID_128 \
    0xa0, 0x11, 0x64, 0x3d, 0x2f, 0x9b, 0xe2, 0x99, \
    0x92, 0x4d, 0x2b, 0x8d, 0x05, 0x00, 0x34, 0x5c

/* Characteristic UUID definitions for string formatting */
#define OTA_SERVICE_UUID_STR  "5c340001-8d2b-4d92-99e2-9b2f3d6411a0"
#define OTA_CONTROL_UUID_STR  "5c340002-8d2b-4d92-99e2-9b2f3d6411a0"
#define OTA_DATA_UUID_STR     "5c340003-8d2b-4d92-99e2-9b2f3d6411a0"
#define OTA_STATUS_UUID_STR   "5c340004-8d2b-4d92-99e2-9b2f3d6411a0"
#define OTA_AUTH_UUID_STR     "5c340005-8d2b-4d92-99e2-9b2f3d6411a0"

/* Protocol Constants */
#define OTA_CHUNK_MAX_PAYLOAD        238
#define OTA_SHA256_LEN               32
#define OTA_SIGNATURE_RAW_LEN        64   /* Raw 64-byte ECDSA P-256 (r=32, s=32) */
#define OTA_TARGET_ID_LEN            16
#define OTA_NONCE_LEN                16
#define OTA_AUTH_TAG_LEN             32   /* HMAC-SHA256 */
#define OTA_DEVICE_ID_LEN            16

/* Control Command Types (Gateway -> Target) */
#define OTA_CMD_AUTH_CHALLENGE       0x10 /* Mutual device challenge */
#define OTA_CMD_START_SESSION        0x01 /* Begin update session with signed manifest data */
#define OTA_CMD_FINISH_SESSION       0x02 /* Commit session, verify final hash & activate boot */
#define OTA_CMD_ABORT_SESSION        0x03 /* Abort session and cancel staging */
#define OTA_CMD_QUERY_STATUS         0x04 /* Query current state & rollback status */

/* Status / Response Codes (Target -> Gateway) */
#define OTA_STATUS_OK                0x00 /* ACK / OK */
#define OTA_STATUS_ERR_AUTH_FAIL     0x01 /* Authentication failed / signature invalid */
#define OTA_STATUS_ERR_INVALID_SIZE  0x02 /* Image size exceeds partition or 0 */
#define OTA_STATUS_ERR_ROLLBACK      0x03 /* Security version < min allowed anti-rollback */
#define OTA_STATUS_ERR_WRITE_FAIL    0x04 /* Flash write failure */
#define OTA_STATUS_ERR_HASH_MISMATCH 0x05 /* Image SHA-256 digest mismatch */
#define OTA_STATUS_ERR_SEQUENCE      0x06 /* Out-of-order sequence number received */
#define OTA_STATUS_ERR_ALREADY_BUSY  0x07 /* Session already in progress */
#define OTA_STATUS_ERR_TARGET_ID     0x08 /* Target hardware identifier mismatch */
#define OTA_STATUS_ERR_SIG_INVALID   0x09 /* Cryptographic digital signature check failed */
#define OTA_STATUS_ERR_TIMEOUT       0x0A /* Transfer timeout */
#define OTA_STATUS_BOOT_CONFIRMED    0x20 /* New image successfully booted and confirmed */
#define OTA_STATUS_ROLLBACK_OCCURRED 0x21 /* App crashed or health check failed, rolled back */
#define OTA_STATUS_ERR_GENERIC       0xFF

#pragma pack(push, 1)

/* 1. Device Authentication Challenge (Gateway -> Target) */
typedef struct {
    uint8_t  cmd;                        /* OTA_CMD_AUTH_CHALLENGE (0x10) */
    uint8_t  nonce[OTA_NONCE_LEN];       /* Gateway random nonce N_g */
} ota_cmd_challenge_t;

/* 2. Device Authentication Response (Target -> Gateway) */
typedef struct {
    uint8_t  status;                     /* OTA_STATUS_OK or ERR */
    char     device_id[OTA_DEVICE_ID_LEN]; /* Unique Hardware ID */
    uint8_t  device_auth_tag[OTA_AUTH_TAG_LEN]; /* HMAC-SHA256(nonce, DeviceKey) */
    uint32_t current_security_version;   /* Currently installed anti-rollback counter */
    uint32_t current_app_version;        /* Current running application version */
} ota_auth_response_t;

/* 3. Session Start Command (Gateway -> Target) */
typedef struct {
    uint8_t  cmd;                        /* OTA_CMD_START_SESSION (0x01) */
    uint8_t  protocol_version;           /* OTA_PROTOCOL_VERSION_V2 (0x02) */
    uint32_t image_size;                 /* Total size of firmware image in bytes */
    uint32_t version;                    /* New application version */
    uint32_t security_version;           /* Anti-rollback security counter */
    uint8_t  sha256[OTA_SHA256_LEN];     /* Expected SHA-256 digest of image */
    char     target_id[OTA_TARGET_ID_LEN];/* Expected target device ID */
    uint8_t  signature[OTA_SIGNATURE_RAW_LEN]; /* ECDSA P-256 raw signature (r, s) */
} ota_cmd_start_v2_t;

/* 4. Session Finish Command (Gateway -> Target) */
typedef struct {
    uint8_t  cmd;                        /* OTA_CMD_FINISH_SESSION (0x02) */
    uint32_t total_written;              /* Total bytes written */
    uint8_t  sha256[OTA_SHA256_LEN];     /* Redundant final SHA-256 verification */
} ota_cmd_finish_v2_t;

/* 5. Session Abort Command (Gateway -> Target) */
typedef struct {
    uint8_t  cmd;                        /* OTA_CMD_ABORT_SESSION (0x03) */
    uint8_t  reason;                     /* Error code or abort reason */
} ota_cmd_abort_v2_t;

/* 6. Data Packet Chunk Layout */
typedef struct {
    uint32_t seq_num;                    /* Monotonic sequence index (0, 1, 2, ...) */
    uint16_t data_len;                   /* Chunk payload length in bytes (<= 238) */
    uint8_t  payload[OTA_CHUNK_MAX_PAYLOAD];
} ota_data_chunk_v2_t;

/* 7. Status / Notification Response Packet */
typedef struct {
    uint8_t  status;                     /* OTA_STATUS_* */
    uint32_t received_bytes;             /* Bytes received and flashed so far */
    uint32_t next_expected_seq;          /* Next expected chunk sequence */
    uint8_t  flags;                      /* Bit 0: bootloader rollback supported */
} ota_status_resp_v2_t;

#pragma pack(pop)

#endif /* OTA_PROTOCOL_V2_H */
