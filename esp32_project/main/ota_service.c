#include "ota_service.h"
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "esp_log.h"
#include "esp_err.h"
#include "esp_system.h"

#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_bt_device.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_gatt_common_api.h"

#include "ota_protocol.h"
#include "ota_security.h"
#include "ota_storage.h"
#include "esp_ota_ops.h"

static const char *TAG = "OTA_SERVICE";
#define DEVICE_NAME "SecureOTA_ESP32"

#define OTA_APP_ID 0
#define OTA_SERVICE_HANDLES 15

typedef enum {
    OTA_EVT_CHALLENGE,
    OTA_EVT_START,
    OTA_EVT_DATA,
    OTA_EVT_FINISH,
    OTA_EVT_ABORT
} ota_evt_type_t;

typedef struct {
    ota_evt_type_t type;
    union {
        ota_cmd_challenge_t challenge_cmd;
        ota_cmd_start_v2_t start_cmd;
        ota_cmd_finish_v2_t finish_cmd;
        ota_data_chunk_v2_t data_chunk;
        uint8_t abort_reason;
    } body;
} ota_queue_evt_t;

static QueueHandle_t s_ota_queue = NULL;
static ota_security_ctx_t s_security_ctx;
static ota_storage_ctx_t s_storage_ctx;

static esp_gatt_if_t s_gatts_if = ESP_GATT_IF_NONE;
static uint16_t s_conn_id = 0;
static bool s_is_connected = false;
static bool s_service_started = false;

static uint16_t s_service_handle = 0;
static uint16_t s_control_handle = 0;
static uint16_t s_data_handle = 0;
static uint16_t s_status_handle = 0;
static uint16_t s_auth_handle = 0;

static uint8_t s_adv_config_flags = 0;
#define ADV_CONFIG_FLAG   (1 << 0)
#define SCAN_CONFIG_FLAG  (1 << 1)

/* 128-bit UUIDs for V2 */
static uint8_t s_service_uuid128[16] = { OTA_SERVICE_UUID_128 };
static uint8_t s_control_uuid128[16] = { OTA_CONTROL_UUID_128 };
static uint8_t s_data_uuid128[16]    = { OTA_DATA_UUID_128 };
static uint8_t s_status_uuid128[16]  = { OTA_STATUS_UUID_128 };
static uint8_t s_auth_uuid128[16]    = { OTA_AUTH_UUID_128 };



static esp_bt_uuid_t s_control_uuid = {
    .len = ESP_UUID_LEN_128,
};

static esp_bt_uuid_t s_data_uuid = {
    .len = ESP_UUID_LEN_128,
};

static esp_bt_uuid_t s_status_uuid = {
    .len = ESP_UUID_LEN_128,
};

static esp_bt_uuid_t s_auth_uuid = {
    .len = ESP_UUID_LEN_128,
};

static esp_bt_uuid_t s_cccd_uuid = {
    .len = ESP_UUID_LEN_16,
    .uuid.uuid16 = ESP_GATT_UUID_CHAR_CLIENT_CONFIG
};

static esp_ble_adv_params_t s_adv_params = {
    .adv_int_min       = 0x20,
    .adv_int_max       = 0x40,
    .adv_type          = ADV_TYPE_IND,
    .own_addr_type     = BLE_ADDR_TYPE_PUBLIC,
    .channel_map       = ADV_CHNL_ALL,
    .adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY
};

bool ota_service_is_connected(void)
{
    return s_is_connected;
}

static void send_status_notify_v2(uint8_t status, uint32_t bytes, uint32_t next_seq, uint8_t flags)
{
    if (!s_is_connected || s_gatts_if == ESP_GATT_IF_NONE || s_status_handle == 0) {
        return;
    }

    ota_status_resp_v2_t resp;
    resp.status = status;
    resp.received_bytes = bytes;
    resp.next_expected_seq = next_seq;
    resp.flags = flags;

    esp_ble_gatts_send_indicate(
        s_gatts_if,
        s_conn_id,
        s_status_handle,
        sizeof(resp),
        (uint8_t *)&resp,
        false
    );
}

static void reboot_task(void *pvParameters)
{
    ESP_LOGW(TAG, "Reboot scheduled in 2 seconds to activate new image...");
    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();
    vTaskDelete(NULL);
}

static void ota_worker_task(void *pvParameters)
{
    ota_queue_evt_t evt;

    for (;;) {
        if (xQueueReceive(s_ota_queue, &evt, portMAX_DELAY) != pdPASS) {
            continue;
        }

        switch (evt.type) {
        case OTA_EVT_CHALLENGE: {
            ESP_LOGI(TAG, "Worker: Processing OTA_CMD_AUTH_CHALLENGE...");
            ota_auth_response_t auth_resp;
            esp_err_t err = ota_security_generate_auth_response(evt.body.challenge_cmd.nonce, &auth_resp);
            if (err == ESP_OK && s_auth_handle != 0) {
                esp_ble_gatts_send_indicate(
                    s_gatts_if,
                    s_conn_id,
                    s_auth_handle,
                    sizeof(auth_resp),
                    (uint8_t *)&auth_resp,
                    false
                );
            }
            break;
        }

        case OTA_EVT_START: {
            ESP_LOGI(TAG, "Worker: Processing OTA_START request V2...");
            esp_err_t sec_err = ota_security_validate_start_v2(&s_security_ctx, &evt.body.start_cmd);
            if (sec_err != ESP_OK) {
                uint8_t code = OTA_STATUS_ERR_GENERIC;
                if (sec_err == ESP_ERR_INVALID_VERSION) code = OTA_STATUS_ERR_ROLLBACK;
                else if (sec_err == ESP_ERR_NOT_SUPPORTED) code = OTA_STATUS_ERR_TARGET_ID;
                else if (sec_err == ESP_ERR_INVALID_SIZE) code = OTA_STATUS_ERR_INVALID_SIZE;
                else if (sec_err == ESP_ERR_INVALID_CRC) code = OTA_STATUS_ERR_SIG_INVALID;

                send_status_notify_v2(code, 0, 0, 0x01);
                break;
            }

            esp_err_t store_err = ota_storage_start(&s_storage_ctx, evt.body.start_cmd.image_size);
            if (store_err != ESP_OK) {
                send_status_notify_v2(OTA_STATUS_ERR_WRITE_FAIL, 0, 0, 0x01);
                break;
            }

            send_status_notify_v2(OTA_STATUS_OK, 0, 0, 0x01);
            break;
        }

        case OTA_EVT_DATA: {
            if (!s_storage_ctx.in_progress) {
                ESP_LOGW(TAG, "Ignoring chunk: No active OTA session");
                send_status_notify_v2(OTA_STATUS_ERR_GENERIC, 0, 0, 0x01);
                break;
            }

            uint32_t seq = evt.body.data_chunk.seq_num;
            uint16_t len = evt.body.data_chunk.data_len;

            esp_err_t err = ota_storage_write_chunk(&s_storage_ctx, seq, evt.body.data_chunk.payload, len);
            if (err != ESP_OK) {
                uint8_t code = (err == ESP_ERR_INVALID_SEQ) ? OTA_STATUS_ERR_SEQUENCE : OTA_STATUS_ERR_WRITE_FAIL;
                send_status_notify_v2(code, s_storage_ctx.written_size, s_storage_ctx.next_expected_seq, 0x01);
                ota_storage_abort(&s_storage_ctx);
                break;
            }

            ota_security_update_hash(&s_security_ctx, evt.body.data_chunk.payload, len);

            /* Windowed ACK every 16 chunks or on completion */
            if ((s_storage_ctx.next_expected_seq % 16 == 0) || 
                (s_storage_ctx.written_size == s_storage_ctx.image_size)) {
                send_status_notify_v2(OTA_STATUS_OK, s_storage_ctx.written_size, s_storage_ctx.next_expected_seq, 0x01);
            }
            break;
        }

        case OTA_EVT_FINISH: {
            ESP_LOGI(TAG, "Worker: Processing OTA_FINISH request V2...");
            if (!s_storage_ctx.in_progress) {
                send_status_notify_v2(OTA_STATUS_ERR_GENERIC, 0, 0, 0x01);
                break;
            }

            esp_err_t sec_err = ota_security_verify_final_v2(&s_security_ctx, evt.body.finish_cmd.sha256);
            if (sec_err != ESP_OK) {
                ESP_LOGE(TAG, "SHA-256 verification failed on OTA finish!");
                send_status_notify_v2(OTA_STATUS_ERR_HASH_MISMATCH, s_storage_ctx.written_size, 0, 0x01);
                ota_storage_abort(&s_storage_ctx);
                break;
            }

            esp_err_t store_err = ota_storage_finish(&s_storage_ctx);
            if (store_err != ESP_OK) {
                ESP_LOGE(TAG, "OTA finish storage activation failed!");
                send_status_notify_v2(OTA_STATUS_ERR_WRITE_FAIL, s_storage_ctx.written_size, 0, 0x01);
                break;
            }

            /* Update minimum allowed security version in NVS */
            ota_security_set_min_security_version(s_security_ctx.target_security_version);

            send_status_notify_v2(OTA_STATUS_OK, s_storage_ctx.written_size, s_storage_ctx.next_expected_seq, 0x01);
            ESP_LOGI(TAG, "OTA Update Staged Successfully! ESP32 restarting into test boot...");

            xTaskCreate(reboot_task, "reboot_task", 2048, NULL, 5, NULL);
            break;
        }

        case OTA_EVT_ABORT:
            ESP_LOGW(TAG, "Worker: Aborting OTA session");
            ota_storage_abort(&s_storage_ctx);
            send_status_notify_v2(OTA_STATUS_OK, 0, 0, 0x01);
            break;
        }
    }
}

static void start_advertising_if_ready(void)
{
    if (s_adv_config_flags == 0) {
        esp_ble_gap_start_advertising(&s_adv_params);
    }
}

static void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT:
        s_adv_config_flags &= (~ADV_CONFIG_FLAG);
        start_advertising_if_ready();
        break;
    case ESP_GAP_BLE_SCAN_RSP_DATA_SET_COMPLETE_EVT:
        s_adv_config_flags &= (~SCAN_CONFIG_FLAG);
        start_advertising_if_ready();
        break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
        if (param->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "BLE Advertising active as '%s'", DEVICE_NAME);
        } else {
            ESP_LOGE(TAG, "BLE Advertising start failed: %d", param->adv_start_cmpl.status);
        }
        break;
    default:
        break;
    }
}

static void gatts_profile_event_handler(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if, esp_ble_gatts_cb_param_t *param)
{
    switch (event) {
    case ESP_GATTS_REG_EVT:
        s_gatts_if = gatts_if;
        esp_ble_gap_set_device_name(DEVICE_NAME);

        /* Set 128-bit UUID service in advertisement */
        static esp_ble_adv_data_t adv_data = {
            .set_scan_rsp = false,
            .include_name = true,
            .include_txpower = true,
            .min_interval = 0x0006,
            .max_interval = 0x0010,
            .appearance = 0x00,
            .manufacturer_len = 0,
            .p_manufacturer_data = NULL,
            .service_data_len = 0,
            .p_service_data = NULL,
            .service_uuid_len = 16,
            .p_service_uuid = s_service_uuid128,
            .flag = (ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT),
        };
        s_adv_config_flags |= ADV_CONFIG_FLAG;
        esp_ble_gap_config_adv_data(&adv_data);

        static esp_ble_adv_data_t scan_rsp_data = {
            .set_scan_rsp = true,
            .include_name = true,
            .include_txpower = false,
            .service_uuid_len = 16,
            .p_service_uuid = s_service_uuid128,
        };
        s_adv_config_flags |= SCAN_CONFIG_FLAG;
        esp_ble_gap_config_adv_data(&scan_rsp_data);

        esp_gatt_srvc_id_t service_id;
        service_id.is_primary = true;
        service_id.id.inst_id = 0x00;
        service_id.id.uuid.len = ESP_UUID_LEN_128;
        memcpy(service_id.id.uuid.uuid.uuid128, s_service_uuid128, 16);
        esp_ble_gatts_create_service(gatts_if, &service_id, OTA_SERVICE_HANDLES);
        break;

    case ESP_GATTS_CREATE_EVT:
        s_service_handle = param->create.service_handle;
        esp_ble_gatts_start_service(s_service_handle);

        memcpy(s_control_uuid.uuid.uuid128, s_control_uuid128, 16);
        esp_ble_gatts_add_char(s_service_handle, &s_control_uuid,
                               ESP_GATT_PERM_WRITE,
                               ESP_GATT_CHAR_PROP_BIT_WRITE,
                               NULL, NULL);

        memcpy(s_data_uuid.uuid.uuid128, s_data_uuid128, 16);
        esp_ble_gatts_add_char(s_service_handle, &s_data_uuid,
                               ESP_GATT_PERM_WRITE,
                               ESP_GATT_CHAR_PROP_BIT_WRITE_NR,
                               NULL, NULL);

        memcpy(s_status_uuid.uuid.uuid128, s_status_uuid128, 16);
        esp_ble_gatts_add_char(s_service_handle, &s_status_uuid,
                               ESP_GATT_PERM_READ,
                               ESP_GATT_CHAR_PROP_BIT_NOTIFY,
                               NULL, NULL);

        memcpy(s_auth_uuid.uuid.uuid128, s_auth_uuid128, 16);
        esp_ble_gatts_add_char(s_service_handle, &s_auth_uuid,
                               ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                               ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_WRITE |
                               ESP_GATT_CHAR_PROP_BIT_NOTIFY | ESP_GATT_CHAR_PROP_BIT_INDICATE,
                               NULL, NULL);
        break;

    case ESP_GATTS_START_EVT:
        s_service_started = true;
        break;

    case ESP_GATTS_ADD_CHAR_EVT:
        if (memcmp(param->add_char.char_uuid.uuid.uuid128, s_control_uuid128, 16) == 0) {
            s_control_handle = param->add_char.attr_handle;
        } else if (memcmp(param->add_char.char_uuid.uuid.uuid128, s_data_uuid128, 16) == 0) {
            s_data_handle = param->add_char.attr_handle;
        } else if (memcmp(param->add_char.char_uuid.uuid.uuid128, s_status_uuid128, 16) == 0) {
            s_status_handle = param->add_char.attr_handle;
            esp_ble_gatts_add_char_descr(s_service_handle, &s_cccd_uuid,
                                         ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                                         NULL, NULL);
        } else if (memcmp(param->add_char.char_uuid.uuid.uuid128, s_auth_uuid128, 16) == 0) {
            s_auth_handle = param->add_char.attr_handle;
            esp_ble_gatts_add_char_descr(s_service_handle, &s_cccd_uuid,
                                         ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                                         NULL, NULL);
        }
        break;

    case ESP_GATTS_CONNECT_EVT:
        s_conn_id = param->connect.conn_id;
        s_is_connected = true;
        ESP_LOGI(TAG, "BLE Client Connected! Connection ID: %d", s_conn_id);
        break;

    case ESP_GATTS_DISCONNECT_EVT:
        s_is_connected = false;
        ESP_LOGI(TAG, "BLE Client Disconnected. Restarting advertising...");
        esp_ble_gap_start_advertising(&s_adv_params);
        break;

    case ESP_GATTS_WRITE_EVT:
        if (param->write.is_prep) {
            break;
        }

        if (param->write.handle == s_control_handle) {
            if (param->write.len < 1) break;
            uint8_t cmd = param->write.value[0];
            ota_queue_evt_t evt;

            if (cmd == OTA_CMD_START_SESSION && param->write.len >= sizeof(ota_cmd_start_v2_t)) {
                evt.type = OTA_EVT_START;
                memcpy(&evt.body.start_cmd, param->write.value, sizeof(ota_cmd_start_v2_t));
                xQueueSend(s_ota_queue, &evt, 0);
            } else if (cmd == OTA_CMD_FINISH_SESSION && param->write.len >= sizeof(ota_cmd_finish_v2_t)) {
                evt.type = OTA_EVT_FINISH;
                memcpy(&evt.body.finish_cmd, param->write.value, sizeof(ota_cmd_finish_v2_t));
                xQueueSend(s_ota_queue, &evt, 0);
            } else if (cmd == OTA_CMD_ABORT_SESSION) {
                evt.type = OTA_EVT_ABORT;
                evt.body.abort_reason = (param->write.len >= 2) ? param->write.value[1] : 0;
                xQueueSend(s_ota_queue, &evt, 0);
            } else if (cmd == OTA_CMD_QUERY_STATUS) {
                esp_ota_img_states_t ota_state = ESP_OTA_IMG_UNDEFINED;
                const esp_partition_t *running = esp_ota_get_running_partition();
                uint8_t status_code = OTA_STATUS_OK;

                if (running && esp_ota_get_state_partition(running, &ota_state) == ESP_OK) {
                    if (ota_state == ESP_OTA_IMG_VALID) {
                        status_code = OTA_STATUS_BOOT_CONFIRMED;
                    } else if (ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
                        status_code = OTA_STATUS_ERR_ROLLBACK;
                    } else if (ota_state == ESP_OTA_IMG_ABORTED || ota_state == ESP_OTA_IMG_INVALID) {
                        status_code = OTA_STATUS_ROLLBACK_OCCURRED;
                    }
                }
                ESP_LOGI(TAG, "Responding to OTA_CMD_QUERY_STATUS: 0x%02x (running partition state: 0x%x)",
                         status_code, ota_state);
                send_status_notify_v2(status_code, CURRENT_FIRMWARE_VERSION, ota_security_get_min_security_version(), 0x01);
            }
            if (param->write.need_rsp) {
                esp_ble_gatts_send_response(gatts_if, param->write.conn_id, param->write.trans_id, ESP_GATT_OK, NULL);
            }
        } else if (param->write.handle == s_auth_handle) {
            if (param->write.len >= sizeof(ota_cmd_challenge_t)) {
                ota_queue_evt_t evt;
                evt.type = OTA_EVT_CHALLENGE;
                memcpy(&evt.body.challenge_cmd, param->write.value, sizeof(ota_cmd_challenge_t));
                xQueueSend(s_ota_queue, &evt, 0);
            }
            if (param->write.need_rsp) {
                esp_ble_gatts_send_response(gatts_if, param->write.conn_id, param->write.trans_id, ESP_GATT_OK, NULL);
            }
        } else if (param->write.handle == s_data_handle) {
            if (param->write.len >= 6) { /* 4 seq + 2 len */
                ota_queue_evt_t evt;
                evt.type = OTA_EVT_DATA;
                memcpy(&evt.body.data_chunk.seq_num, param->write.value, 4);
                memcpy(&evt.body.data_chunk.data_len, param->write.value + 4, 2);
                uint16_t plen = evt.body.data_chunk.data_len;
                if (plen <= OTA_CHUNK_MAX_PAYLOAD && param->write.len >= 6 + plen) {
                    memcpy(evt.body.data_chunk.payload, param->write.value + 6, plen);
                    xQueueSend(s_ota_queue, &evt, portMAX_DELAY);
                }
            }
        }
        break;

    default:
        break;
    }
}

esp_err_t ota_service_init(void)
{
    s_ota_queue = xQueueCreate(32, sizeof(ota_queue_evt_t));
    if (!s_ota_queue) {
        return ESP_ERR_NO_MEM;
    }

    xTaskCreate(ota_worker_task, "ota_worker", 8192, NULL, 5, NULL);

    ota_security_init();

    esp_err_t ret = esp_ble_gatts_register_callback(gatts_profile_event_handler);
    if (ret != ESP_OK) return ret;

    ret = esp_ble_gap_register_callback(gap_event_handler);
    if (ret != ESP_OK) return ret;

    ret = esp_ble_gatts_app_register(OTA_APP_ID);
    if (ret != ESP_OK) return ret;

    return esp_ble_gatt_set_local_mtu(247);
}
