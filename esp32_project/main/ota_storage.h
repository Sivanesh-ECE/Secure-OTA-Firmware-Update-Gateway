#ifndef OTA_STORAGE_H
#define OTA_STORAGE_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"

#define ESP_ERR_INVALID_SEQ (ESP_ERR_OTA_BASE + 0x10)

typedef struct {
    esp_ota_handle_t ota_handle;
    const esp_partition_t *update_partition;
    uint32_t image_size;
    uint32_t written_size;
    uint32_t next_expected_seq;
    bool in_progress;
} ota_storage_ctx_t;

esp_err_t ota_storage_start(ota_storage_ctx_t *ctx, uint32_t image_size);
esp_err_t ota_storage_write_chunk(ota_storage_ctx_t *ctx, uint32_t seq_num, const uint8_t *data, uint16_t len);
esp_err_t ota_storage_finish(ota_storage_ctx_t *ctx);
void ota_storage_abort(ota_storage_ctx_t *ctx);

#endif /* OTA_STORAGE_H */
