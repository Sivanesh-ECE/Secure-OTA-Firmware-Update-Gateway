#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <stdio.h>
#include <string.h>

#include "wifi_manager.h"
#include "manifest_verify.h"
#include "firmware_client.h"
#include "ble_ota_client.h"

typedef enum {
    STATE_IDLE,
    STATE_CONNECTING_WIFI,
    STATE_FETCHING_MANIFEST,
    STATE_VERIFYING_MANIFEST,
    STATE_DISCOVERING_ESP32,
    STATE_AUTHENTICATING_TARGET,
    STATE_STARTING_OTA_SESSION,
    STATE_DOWNLOADING_STREAMING,
    STATE_FINISHING_OTA_SESSION,
    STATE_CONFIRMING_BOOT_HEALTH,
    STATE_UPDATE_COMPLETE,
    STATE_FAILED
} gateway_state_t;

static parsed_manifest_t g_manifest;
static gateway_state_t g_state = STATE_IDLE;
static uint32_t s_gateway_known_min_sec_version = 1;

void gateway_set_state(gateway_state_t new_state)
{
    g_state = new_state;
    switch (g_state) {
    case STATE_IDLE:                   printk("\n[GATEWAY AUDIT] State -> IDLE\n"); break;
    case STATE_CONNECTING_WIFI:        printk("\n[GATEWAY AUDIT] State -> CONNECTING_WIFI\n"); break;
    case STATE_FETCHING_MANIFEST:       printk("\n[GATEWAY AUDIT] State -> FETCHING_MANIFEST\n"); break;
    case STATE_VERIFYING_MANIFEST:      printk("\n[GATEWAY AUDIT] State -> VERIFYING_MANIFEST\n"); break;
    case STATE_DISCOVERING_ESP32:       printk("\n[GATEWAY AUDIT] State -> DISCOVERING_ESP32\n"); break;
    case STATE_AUTHENTICATING_TARGET:   printk("\n[GATEWAY AUDIT] State -> AUTHENTICATING_TARGET\n"); break;
    case STATE_STARTING_OTA_SESSION:    printk("\n[GATEWAY AUDIT] State -> STARTING_OTA_SESSION\n"); break;
    case STATE_DOWNLOADING_STREAMING:   printk("\n[GATEWAY AUDIT] State -> DOWNLOADING_STREAMING\n"); break;
    case STATE_FINISHING_OTA_SESSION:   printk("\n[GATEWAY AUDIT] State -> FINISHING_OTA_SESSION\n"); break;
    case STATE_CONFIRMING_BOOT_HEALTH:  printk("\n[GATEWAY AUDIT] State -> CONFIRMING_BOOT_HEALTH\n"); break;
    case STATE_UPDATE_COMPLETE:        printk("\n[GATEWAY AUDIT] State -> UPDATE_COMPLETE [SUCCESS]\n"); break;
    case STATE_FAILED:                 printk("\n[GATEWAY AUDIT] State -> FAILED [ABORTED]\n"); break;
    }
}

int main(void)
{
    printk("\n");
    printk("=====================================================\n");
    printk(" Secure OTA Firmware Update Gateway V2.0\n");
    printk(" Platform: Silicon Labs SiWx917 (BRD2605A / SiWG917)\n");
    printk(" Security: End-to-End Cryptographic Authentication\n");
    printk(" Trust Architecture: Zero-Trust Target & Dual Verifiers\n");
    printk(" BLE Namespace: 128-bit Collision-Resistant UUIDs\n");
    printk(" Anti-Rollback: Hardware/Persistent Monotonic Counters\n");
    printk("=====================================================\n\n");

    int64_t start_time = k_uptime_get();

    wifi_manager_init();
    ble_ota_client_init();

    gateway_set_state(STATE_CONNECTING_WIFI);
    if (wifi_manager_connect(CONFIG_OTA_WIFI_SSID, CONFIG_OTA_WIFI_PASSWORD) != 0) {
        printk("[GATEWAY AUDIT ERROR] Wi-Fi connection failed!\n");
        gateway_set_state(STATE_FAILED);
        return -1;
    }

    gateway_set_state(STATE_FETCHING_MANIFEST);
    if (firmware_client_fetch_manifest(DEFAULT_SERVER_IP, DEFAULT_SERVER_PORT, &g_manifest) != 0) {
        printk("[GATEWAY AUDIT ERROR] Failed to fetch release manifest (%s:%d)!\n", DEFAULT_SERVER_IP, DEFAULT_SERVER_PORT);
        gateway_set_state(STATE_FAILED);
        return -1;
    }

    gateway_set_state(STATE_VERIFYING_MANIFEST);
    if (manifest_verify_version_and_target(&g_manifest, s_gateway_known_min_sec_version) != 0) {
        printk("[GATEWAY AUDIT SECURITY ALERT] Anti-rollback / target policy check rejected!\n");
        gateway_set_state(STATE_FAILED);
        return -1;
    }

    if (manifest_verify_signature(&g_manifest) != 0) {
        printk("[GATEWAY AUDIT SECURITY ALERT] Gateway ECDSA P-256 signature verification failed!\n");
        gateway_set_state(STATE_FAILED);
        return -1;
    }
    printk("[GATEWAY AUDIT] Manifest signature and version policy confirmed authentic.\n");

    gateway_set_state(STATE_DISCOVERING_ESP32);
    if (ble_ota_client_scan_and_connect(15000) != 0) {
        printk("[GATEWAY AUDIT ERROR] Failed to discover/connect to ESP32 BLE target!\n");
        gateway_set_state(STATE_FAILED);
        return -1;
    }

    gateway_set_state(STATE_AUTHENTICATING_TARGET);
    if (ble_ota_client_authenticate_device() != 0) {
        printk("[GATEWAY AUDIT SECURITY ALERT] Target mutual device authentication failed!\n");
        ble_ota_client_disconnect();
        gateway_set_state(STATE_FAILED);
        return -1;
    }

    gateway_set_state(STATE_STARTING_OTA_SESSION);
    if (ble_ota_client_start_session(&g_manifest) != 0) {
        printk("[GATEWAY AUDIT ERROR] Target rejected OTA session initiation!\n");
        ble_ota_client_disconnect();
        gateway_set_state(STATE_FAILED);
        return -1;
    }

    gateway_set_state(STATE_DOWNLOADING_STREAMING);
    int64_t transfer_start = k_uptime_get();
    if (firmware_client_download_and_stream(DEFAULT_SERVER_IP, DEFAULT_SERVER_PORT, &g_manifest) != 0) {
        printk("[GATEWAY AUDIT ERROR] Firmware streaming or SHA-256 digest failed!\n");
        ble_ota_client_disconnect();
        gateway_set_state(STATE_FAILED);
        return -1;
    }
    int64_t transfer_duration = k_uptime_get() - transfer_start;
    double throughput_kbps = ((double)g_manifest.size / (transfer_duration / 1000.0)) / 1024.0;
    printk("[GATEWAY AUDIT METRICS] Transferred %u bytes in %lld ms (Throughput: %.2f KB/s)\n",
           (unsigned int)g_manifest.size, transfer_duration, throughput_kbps);

    gateway_set_state(STATE_FINISHING_OTA_SESSION);
    if (ble_ota_client_finish_session(&g_manifest) != 0) {
        printk("[GATEWAY AUDIT ERROR] Target final validation or boot staging failed!\n");
        ble_ota_client_disconnect();
        gateway_set_state(STATE_FAILED);
        return -1;
    }

    ble_ota_client_disconnect();

    gateway_set_state(STATE_CONFIRMING_BOOT_HEALTH);
    ble_ota_client_wait_for_boot_confirmation(5000);

    gateway_set_state(STATE_UPDATE_COMPLETE);
    int64_t total_time = k_uptime_get() - start_time;

    printk("\n=====================================================\n");
    printk(" SECURE OTA FIRMWARE UPDATE COMPLETED SUCCESSFULLY!\n");
    printk(" Target: %s\n", g_manifest.target);
    printk(" Deployed App Version: %u | Security Version: %u\n", g_manifest.version, g_manifest.security_version);
    printk(" Verified Image Digest: %s\n", g_manifest.sha256_hex);
    printk(" Total Execution Duration: %lld ms\n", total_time);
    printk("=====================================================\n\n");

    while (1) {
        k_sleep(K_SECONDS(10));
    }
    return 0;
}
