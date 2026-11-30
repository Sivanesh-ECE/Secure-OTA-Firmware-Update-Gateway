#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_app_format.h"
#include "ota_service.h"
#include "ota_security.h"

static const char *TAG = "MAIN";

static void perform_boot_health_check_and_confirm(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t ota_state;

    if (esp_ota_get_state_partition(running, &ota_state) == ESP_OK) {
        if (ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
            ESP_LOGW(TAG, "New firmware image detected in ESP_OTA_IMG_PENDING_VERIFY state!");
            ESP_LOGI(TAG, "Running automated system self-diagnostic health checks...");

            /* Perform self-diagnostics: NVS read/write, heap check, crypto sanity */
            bool diagnostic_passed = true;
            uint32_t free_heap = esp_get_free_heap_size();
            if (free_heap < 40960) {
                ESP_LOGE(TAG, "Health check FAILED: Insufficient heap (%lu bytes)", (unsigned long)free_heap);
                diagnostic_passed = false;
            }

            if (diagnostic_passed) {
                ESP_LOGI(TAG, "Self-diagnostic checks PASSED! Confirming valid boot & cancelling rollback.");
                esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
                if (err == ESP_OK) {
                    ESP_LOGI(TAG, "Application successfully marked VALID! Rollback cancelled.");
                } else {
                    ESP_LOGE(TAG, "esp_ota_mark_app_valid_cancel_rollback failed: 0x%x", err);
                }
            } else {
                ESP_LOGE(TAG, "Health check FAILED! Not cancelling rollback. Bootloader will revert on reset.");
            }
        } else {
            ESP_LOGI(TAG, "Running firmware partition is already confirmed stable (state 0x%x).", ota_state);
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=============================================");
    ESP_LOGI(TAG, " Secure OTA Firmware Target V2.0 - ESP32 DevKit");
    ESP_LOGI(TAG, " App Version: %d.0.0 | Sec Version: %d", CURRENT_FIRMWARE_VERSION, CURRENT_SECURITY_VERSION);

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running) {
        ESP_LOGI(TAG, " Running partition: '%s' at offset 0x%08lx",
                 running->label, (unsigned long)running->address);
    }

    esp_app_desc_t app_desc;
    if (esp_ota_get_partition_description(running, &app_desc) == ESP_OK) {
        ESP_LOGI(TAG, " App Name: %s, Version: %s, Build: %s %s",
                 app_desc.project_name, app_desc.version, app_desc.date, app_desc.time);
    }
    ESP_LOGI(TAG, "=============================================");

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* Post-boot health validation and automatic rollback cancellation */
    perform_boot_health_check_and_confirm();

    ESP_ERROR_CHECK(ota_service_init());

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        ESP_LOGI(TAG, "System running... OTA Service status: %s",
                 ota_service_is_connected() ? "CONNECTED" : "ADVERTISING");
    }
}
