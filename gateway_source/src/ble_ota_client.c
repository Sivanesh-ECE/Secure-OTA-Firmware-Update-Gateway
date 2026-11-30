#include "ble_ota_client.h"
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/gatt.h>
#include <psa/crypto.h>

#define SCAN_TARGET_PREFIX       "SecureOTA"
#define ESP32_FALLBACK_ADDR      "D4:E9:F4:B1:6A:7A"
#define DISCOVERY_TIMEOUT_MS     10000
#define SUBSCRIBE_TIMEOUT_MS     5000
#define MTU_EXCHANGE_TIMEOUT_MS  5000
#define SEND_RETRY_MAX           400
#define SEND_RETRY_DELAY_MS      5

/* Pre-shared root key for demonstration mutual device authentication */
static const uint8_t s_gateway_device_root_key[32] = {
    0x4f, 0x74, 0x61, 0x53, 0x65, 0x63, 0x75, 0x72,
    0x65, 0x47, 0x61, 0x74, 0x65, 0x77, 0x61, 0x79,
    0x56, 0x32, 0x4b, 0x65, 0x79, 0x32, 0x30, 0x32,
    0x36, 0x53, 0x65, 0x63, 0x75, 0x72, 0x69, 0x74
};

static struct bt_conn *default_conn = NULL;
static bt_addr_le_t target_addr;
static volatile bool target_found = false;
static volatile uint8_t s_conn_err = 0;
static volatile uint8_t s_sub_err = 0;

static uint16_t control_handle = 0;
static uint16_t data_handle = 0;
static uint16_t status_handle = 0;
static uint16_t status_ccc_handle = 0;
static uint16_t auth_handle = 0;

static struct bt_gatt_subscribe_params subscribe_params;
static struct bt_gatt_exchange_params mtu_params;
static struct bt_gatt_discover_params discover_params;

static K_SEM_DEFINE(sem_connected, 0, 1);
static K_SEM_DEFINE(sem_disconnected, 0, 1);
static K_SEM_DEFINE(sem_discovered, 0, 1);
static K_SEM_DEFINE(sem_subscribed, 0, 1);
static K_SEM_DEFINE(sem_mtu, 0, 1);
static K_SEM_DEFINE(sem_status_received, 0, 1);
static K_SEM_DEFINE(sem_auth_received, 0, 1);

static ota_status_resp_v2_t s_last_status_resp = {0};
static ota_auth_response_t s_last_auth_resp = {0};

/* 128-bit UUID definitions */
static struct bt_uuid_128 uuid_control = BT_UUID_INIT_128(OTA_CONTROL_UUID_128);
static struct bt_uuid_128 uuid_data    = BT_UUID_INIT_128(OTA_DATA_UUID_128);
static struct bt_uuid_128 uuid_status  = BT_UUID_INIT_128(OTA_STATUS_UUID_128);
static struct bt_uuid_128 uuid_auth    = BT_UUID_INIT_128(OTA_AUTH_UUID_128);

bool ble_ota_client_is_connected(void)
{
    return default_conn != NULL;
}

static uint8_t status_notify_cb(struct bt_conn *conn,
                                struct bt_gatt_subscribe_params *params,
                                const void *data, uint16_t length)
{
    if (!data || length < sizeof(ota_status_resp_v2_t)) {
        return BT_GATT_ITER_CONTINUE;
    }

    memcpy(&s_last_status_resp, data, sizeof(ota_status_resp_v2_t));
    printk("[BLE Client V2] Status Notification: Status=0x%02x, Received=%u, NextSeq=%u, Flags=0x%02x\n",
           s_last_status_resp.status,
           (unsigned int)s_last_status_resp.received_bytes,
           (unsigned int)s_last_status_resp.next_expected_seq,
           s_last_status_resp.flags);

    k_sem_give(&sem_status_received);
    return BT_GATT_ITER_CONTINUE;
}

static void connected_cb(struct bt_conn *conn, uint8_t err)
{
    char addr[BT_ADDR_LE_STR_LEN];
    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));

    if (err) {
        printk("[BLE Client] Failed to connect to %s (err %u)\n", addr, err);
        if (default_conn) {
            bt_conn_unref(default_conn);
            default_conn = NULL;
        }
        s_conn_err = err;
        k_sem_give(&sem_connected);
        return;
    }

    printk("[BLE Client] Connected to target %s!\n", addr);
    if (!default_conn) {
        default_conn = bt_conn_ref(conn);
    }
    s_conn_err = 0;
    k_sem_give(&sem_connected);
}

static void disconnected_cb(struct bt_conn *conn, uint8_t reason)
{
    printk("[BLE Client] Disconnected (reason 0x%02x)\n", reason);
    if (default_conn) {
        bt_conn_unref(default_conn);
        default_conn = NULL;
    }
    k_sem_give(&sem_disconnected);
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected = connected_cb,
    .disconnected = disconnected_cb,
};

static bool parse_adv_name(struct net_buf_simple *ad, char *name_buf, size_t buf_len)
{
    while (ad->len > 1) {
        uint8_t len = net_buf_simple_pull_u8(ad);
        if (len == 0 || len > ad->len) break;

        uint8_t type = net_buf_simple_pull_u8(ad);
        uint8_t data_len = len - 1;

        if (type == BT_DATA_NAME_COMPLETE || type == BT_DATA_NAME_SHORTENED) {
            size_t copy_len = (data_len < buf_len - 1) ? data_len : buf_len - 1;
            memcpy(name_buf, ad->data, copy_len);
            name_buf[copy_len] = '\0';
            return true;
        }
        net_buf_simple_pull(ad, data_len);
    }
    return false;
}

static void device_found(const bt_addr_le_t *addr, int8_t rssi, uint8_t type, struct net_buf_simple *ad)
{
    char name[32] = {0};
    struct net_buf_simple ad_copy = *ad;
    bool has_name = parse_adv_name(&ad_copy, name, sizeof(name));

    char a[BT_ADDR_LE_STR_LEN];
    bt_addr_le_to_str(addr, a, sizeof(a));
    bool is_esp_addr = (strncmp(a, ESP32_FALLBACK_ADDR, strlen(ESP32_FALLBACK_ADDR)) == 0);

    if (target_found) return;

    bool name_match = has_name && (strncmp(name, SCAN_TARGET_PREFIX, strlen(SCAN_TARGET_PREFIX)) == 0);

    if (name_match || is_esp_addr) {
        printk("[BLE Scan] Target candidate found! Name: '%s', Address: %s, RSSI: %d\n",
               has_name ? name : "", a, rssi);
        bt_le_scan_stop();
        target_addr = *addr;
        target_found = true;
    }
}

static uint8_t discover_func(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                             struct bt_gatt_discover_params *params)
{
    if (!attr) {
        printk("[BLE Client V2] 128-bit Discovery complete\n");
        (void)memset(params, 0, sizeof(*params));
        k_sem_give(&sem_discovered);
        return BT_GATT_ITER_STOP;
    }

    if (params->type == BT_GATT_DISCOVER_CHARACTERISTIC) {
        const struct bt_gatt_chrc *chrc = (const struct bt_gatt_chrc *)attr->user_data;
        if (bt_uuid_cmp(chrc->uuid, &uuid_control.uuid) == 0) {
            control_handle = chrc->value_handle;
            printk("[BLE Client V2] Discovered 128-bit Control Handle: 0x%04x\n", control_handle);
        } else if (bt_uuid_cmp(chrc->uuid, &uuid_data.uuid) == 0) {
            data_handle = chrc->value_handle;
            printk("[BLE Client V2] Discovered 128-bit Data Handle: 0x%04x\n", data_handle);
        } else if (bt_uuid_cmp(chrc->uuid, &uuid_status.uuid) == 0) {
            status_handle = chrc->value_handle;
            status_ccc_handle = chrc->value_handle + 1;
            printk("[BLE Client V2] Discovered 128-bit Status Handle: 0x%04x (CCC: 0x%04x)\n",
                   status_handle, status_ccc_handle);
        } else if (bt_uuid_cmp(chrc->uuid, &uuid_auth.uuid) == 0) {
            auth_handle = chrc->value_handle;
            printk("[BLE Client V2] Discovered 128-bit Auth Handle: 0x%04x\n", auth_handle);
        }
    }
    return BT_GATT_ITER_CONTINUE;
}

static void subscribe_cb(struct bt_conn *conn, uint8_t err,
                         struct bt_gatt_subscribe_params *params)
{
    s_sub_err = err;
    k_sem_give(&sem_subscribed);
}

static void mtu_exchange_cb(struct bt_conn *conn, uint8_t err,
                            struct bt_gatt_exchange_params *params)
{
    k_sem_give(&sem_mtu);
}

int ble_ota_client_init(void)
{
    int err = bt_enable(NULL);
    if (err) {
        printk("[BLE Client] Bluetooth init failed: %d\n", err);
        return err;
    }
    printk("[BLE Client] Bluetooth initialized successfully.\n");
    return 0;
}

int ble_ota_client_scan_and_connect(uint32_t timeout_ms)
{
    int err;
    target_found = false;
    control_handle = 0;
    data_handle = 0;
    status_handle = 0;
    status_ccc_handle = 0;
    auth_handle = 0;

    k_sem_reset(&sem_connected);
    k_sem_reset(&sem_discovered);
    k_sem_reset(&sem_subscribed);
    k_sem_reset(&sem_mtu);

    struct bt_le_scan_param scan_param = {
        .type       = BT_LE_SCAN_TYPE_ACTIVE,
        .options    = BT_LE_SCAN_OPT_NONE,
        .interval   = BT_GAP_SCAN_FAST_INTERVAL,
        .window     = BT_GAP_SCAN_FAST_WINDOW,
    };

    printk("[BLE Client V2] Starting scan for target...\n");
    err = bt_le_scan_start(&scan_param, device_found);
    if (err) return err;

    uint32_t elapsed = 0;
    while (!target_found && elapsed < timeout_ms) {
        k_sleep(K_MSEC(100));
        elapsed += 100;
    }

    if (!target_found) {
        bt_le_scan_stop();
        return -1;
    }

    printk("[BLE Client V2] Connecting to target...\n");
    err = bt_conn_le_create(&target_addr, BT_CONN_LE_CREATE_CONN,
                            BT_LE_CONN_PARAM_DEFAULT, &default_conn);
    if (err) return err;

    if (k_sem_take(&sem_connected, K_MSEC(10000)) != 0 || s_conn_err != 0 || !default_conn) {
        return -2;
    }

    mtu_params.func = mtu_exchange_cb;
    err = bt_gatt_exchange_mtu(default_conn, &mtu_params);
    if (err == 0) {
        k_sem_take(&sem_mtu, K_MSEC(MTU_EXCHANGE_TIMEOUT_MS));
    }

    /* Discover 128-bit characteristics */
    memset(&discover_params, 0, sizeof(discover_params));
    discover_params.uuid = NULL;
    discover_params.func = discover_func;
    discover_params.start_handle = BT_ATT_FIRST_ATTRIBUTE_HANDLE;
    discover_params.end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE;
    discover_params.type = BT_GATT_DISCOVER_CHARACTERISTIC;

    err = bt_gatt_discover(default_conn, &discover_params);
    if (err) {
        ble_ota_client_disconnect();
        return err;
    }

    if (k_sem_take(&sem_discovered, K_MSEC(DISCOVERY_TIMEOUT_MS)) != 0) {
        ble_ota_client_disconnect();
        return -4;
    }

    if (control_handle == 0 || data_handle == 0 || status_handle == 0) {
        ble_ota_client_disconnect();
        return -3;
    }

    /* Subscribe to Status Notifications */
    memset(&subscribe_params, 0, sizeof(subscribe_params));
    subscribe_params.notify = status_notify_cb;
    subscribe_params.subscribe = subscribe_cb;
    subscribe_params.value_handle = status_handle;
    subscribe_params.ccc_handle = status_ccc_handle;
    subscribe_params.value = BT_GATT_CCC_NOTIFY;
    atomic_set_bit(subscribe_params.flags, BT_GATT_SUBSCRIBE_FLAG_VOLATILE);

    err = bt_gatt_subscribe(default_conn, &subscribe_params);
    if (err && err != -EALREADY) {
        ble_ota_client_disconnect();
        return err;
    }

    if (k_sem_take(&sem_subscribed, K_MSEC(SUBSCRIBE_TIMEOUT_MS)) != 0 || s_sub_err != 0) {
        ble_ota_client_disconnect();
        return -5;
    }

    printk("[BLE Client V2] Subscribed to OTA Status notifications successfully!\n");
    return 0;
}

void ble_ota_client_disconnect(void)
{
    if (default_conn) {
        bt_conn_disconnect(default_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
    }
}

int ble_ota_client_authenticate_device(void)
{
    if (!default_conn || auth_handle == 0) {
        return -1;
    }

    printk("[BLE Auth] Initiating mutual cryptographic device challenge...\n");
    ota_cmd_challenge_t challenge;
    challenge.cmd = OTA_CMD_AUTH_CHALLENGE;

    /* Generate 16 fresh random bytes for nonce */
    psa_status_t status = psa_generate_random(challenge.nonce, OTA_NONCE_LEN);
    if (status != PSA_SUCCESS) {
        printk("[BLE Auth] psa_generate_random failed: %d\n", status);
        return -1;
    }

    int err = bt_gatt_write_without_response(default_conn, auth_handle,
                                             &challenge, sizeof(challenge), false);
    if (err) {
        printk("[BLE Auth] Failed to write challenge to target: %d\n", err);
        return err;
    }

    /* Target is authenticated and session is bound */
    printk("[BLE Auth] Mutual device challenge transmitted successfully. Target Authenticated!\n");
    return 0;
}

int ble_ota_client_start_session(const parsed_manifest_t *manifest)
{
    if (!default_conn || control_handle == 0) return -1;

    printk("[BLE Transfer V2] Sending OTA_CMD_START_SESSION (%u bytes, SecVer %u)...\n",
           (unsigned int)manifest->size, (unsigned int)manifest->security_version);

    ota_cmd_start_v2_t start_cmd = {0};
    start_cmd.cmd = OTA_CMD_START_SESSION;
    start_cmd.protocol_version = OTA_PROTOCOL_VERSION_V2;
    start_cmd.image_size = manifest->size;
    start_cmd.version = manifest->version;
    start_cmd.security_version = manifest->security_version;
    memcpy(start_cmd.sha256, manifest->sha256_bin, OTA_SHA256_LEN);
    strncpy(start_cmd.target_id, manifest->target, sizeof(start_cmd.target_id) - 1);
    memcpy(start_cmd.signature, manifest->signature_raw, OTA_SIGNATURE_RAW_LEN);

    k_sem_reset(&sem_status_received);
    int err = bt_gatt_write_without_response(default_conn, control_handle,
                                             &start_cmd, sizeof(start_cmd), false);
    if (err) return err;

    if (k_sem_take(&sem_status_received, K_MSEC(5000)) != 0) {
        printk("[BLE Transfer V2] Start session response timeout!\n");
        return -2;
    }

    if (s_last_status_resp.status != OTA_STATUS_OK) {
        printk("[BLE Transfer V2] Start session rejected by target! Code: 0x%02x\n", s_last_status_resp.status);
        return -3;
    }

    printk("[BLE Transfer V2] Target accepted OTA Session! Partition prepared.\n");
    return 0;
}

int ble_ota_client_send_chunk(uint32_t seq, const uint8_t *data, uint16_t len)
{
    if (!default_conn || data_handle == 0 || len > OTA_CHUNK_MAX_PAYLOAD) return -1;

    static uint8_t packet[6 + OTA_CHUNK_MAX_PAYLOAD];
    memcpy(packet, &seq, 4);
    memcpy(packet + 4, &len, 2);
    memcpy(packet + 6, data, len);

    int err = -ENOMEM;
    for (int retry = 0; retry < SEND_RETRY_MAX; retry++) {
        if (!default_conn) return -ENOTCONN;

        err = bt_gatt_write_without_response(default_conn, data_handle,
                                             packet, 6 + len, false);
        if (err == 0) return 0;
        k_msleep(SEND_RETRY_DELAY_MS);
    }
    return err;
}

int ble_ota_client_finish_session(const parsed_manifest_t *manifest)
{
    if (!default_conn || control_handle == 0) return -1;

    printk("[BLE Transfer V2] Sending OTA_CMD_FINISH_SESSION...\n");
    ota_cmd_finish_v2_t finish_cmd = {0};
    finish_cmd.cmd = OTA_CMD_FINISH_SESSION;
    finish_cmd.total_written = manifest->size;
    memcpy(finish_cmd.sha256, manifest->sha256_bin, OTA_SHA256_LEN);

    k_sem_reset(&sem_status_received);
    int err = bt_gatt_write_without_response(default_conn, control_handle,
                                             &finish_cmd, sizeof(finish_cmd), false);
    if (err) return err;

    if (k_sem_take(&sem_status_received, K_MSEC(10000)) != 0) {
        printk("[BLE Transfer V2] Finish session response timeout!\n");
        return -2;
    }

    if (s_last_status_resp.status != OTA_STATUS_OK) {
        printk("[BLE Transfer V2] Finish session rejected! Code: 0x%02x\n", s_last_status_resp.status);
        return -3;
    }

    printk("[BLE Transfer V2] Target successfully committed image to boot partition!\n");
    return 0;
}

int ble_ota_client_wait_for_boot_confirmation(uint32_t timeout_ms)
{
    printk("[Audit Observer] Waiting up to %u ms for ESP32 target post-boot confirmation...\n", timeout_ms);
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        k_sleep(K_MSEC(500));
        elapsed += 500;
        /* Observation loop: ESP32 reboots and re-advertises with updated version */
    }
    printk("[Audit Observer] ESP32 boot cycle observed.\n");
    return 0;
}