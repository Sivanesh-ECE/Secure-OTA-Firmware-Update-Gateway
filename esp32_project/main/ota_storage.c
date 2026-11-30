#include "ota_storage.h"
#include <string.h>
#include "esp_log.h"

static const char *TAG = "OTA_STORAGE";

esp_err_t ota_storage_start(ota_storage_ctx_t *ctx, uint32_t image_size)
{
    if (!ctx || image_size == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    if (ctx->in_progress) {
        ESP_LOGW(TAG, "OTA session already in progress, aborting previous");
        ota_storage_abort(ctx);
    }

    memset(ctx, 0, sizeof(*ctx));

    const esp_partition_t *configured = esp_ota_get_boot_partition();
    const esp_partition_t *running = esp_ota_get_running_partition();

    if (configured != running) {
        ESP_LOGW(TAG, "Configured boot partition at 0x%08lx differs from running 0x%08lx",
                 (unsigned long)configured->address, (unsigned long)running->address);
    }

    ctx->update_partition = esp_ota_get_next_update_partition(NULL);
    if (!ctx->update_partition) {
        ESP_LOGE(TAG, "Failed to locate inactive OTA partition!");
        return ESP_ERR_NOT_FOUND;
    }

    ESP_LOGI(TAG, "Writing OTA update to partition '%s' at offset 0x%08lx (size 0x%08lx)",
             ctx->update_partition->label,
             (unsigned long)ctx->update_partition->address,
             (unsigned long)ctx->update_partition->size);

    if (image_size > ctx->update_partition->size) {
        ESP_LOGE(TAG, "Image size (%lu bytes) exceeds partition size (%lu bytes)",
                 (unsigned long)image_size, (unsigned long)ctx->update_partition->size);
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = esp_ota_begin(ctx->update_partition, image_size, &ctx->ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s (0x%x)", esp_err_to_name(err), err);
        return err;
    }

    ctx->image_size = image_size;
    ctx->written_size = 0;
    ctx->next_expected_seq = 0;
    ctx->in_progress = true;

    ESP_LOGI(TAG, "OTA storage initialized successfully for %lu bytes", (unsigned long)image_size);
    return ESP_OK;
}

esp_err_t ota_storage_write_chunk(ota_storage_ctx_t *ctx, uint32_t seq_num, const uint8_t *data, uint16_t len)
{
    if (!ctx || !ctx->in_progress) {
        return ESP_ERR_INVALID_STATE;
    }

    if (seq_num != ctx->next_expected_seq) {
        ESP_LOGE(TAG, "Sequence error: expected chunk %lu, received %lu",
                 (unsigned long)ctx->next_expected_seq, (unsigned long)seq_num);
        return ESP_ERR_INVALID_SEQ;
    }

    if (ctx->written_size + len > ctx->image_size) {
        ESP_LOGE(TAG, "Overrun error: writing %u bytes at offset %lu exceeds total %lu",
                 len, (unsigned long)ctx->written_size, (unsigned long)ctx->image_size);
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = esp_ota_write(ctx->ota_handle, data, len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_write failed at offset %lu: %s",
                 (unsigned long)ctx->written_size, esp_err_to_name(err));
        return err;
    }

    ctx->written_size += len;
    ctx->next_expected_seq++;

    if (ctx->written_size == ctx->image_size || (ctx->written_size % 65536) < len) {
        ESP_LOGI(TAG, "Progress: %lu / %lu bytes (%.1f%%)",
                 (unsigned long)ctx->written_size,
                 (unsigned long)ctx->image_size,
                 ((float)ctx->written_size / ctx->image_size) * 100.0f);
    }

    return ESP_OK;
}

esp_err_t ota_storage_finish(ota_storage_ctx_t *ctx)
{
    if (!ctx || !ctx->in_progress) {
        return ESP_ERR_INVALID_STATE;
    }

    if (ctx->written_size != ctx->image_size) {
        ESP_LOGE(TAG, "Incomplete image: written %lu / expected %lu bytes",
                 (unsigned long)ctx->written_size, (unsigned long)ctx->image_size);
        ota_storage_abort(ctx);
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = esp_ota_end(ctx->ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end image validation failed: %s", esp_err_to_name(err));
        ctx->in_progress = false;
        return err;
    }

    err = esp_ota_set_boot_partition(ctx->update_partition);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        ctx->in_progress = false;
        return err;
    }

    ctx->in_progress = false;
    ESP_LOGI(TAG, "Boot partition set to '%s'. OTA image activated!", ctx->update_partition->label);
    return ESP_OK;
}

void ota_storage_abort(ota_storage_ctx_t *ctx)
{
    if (ctx && ctx->in_progress) {
        esp_ota_abort(ctx->ota_handle);
        ctx->in_progress = false;
        ESP_LOGW(TAG, "OTA session aborted and resources freed.");
    }
}
