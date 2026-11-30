#ifndef BLE_OTA_CLIENT_H
#define BLE_OTA_CLIENT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "manifest_verify.h"
#include "ota_protocol.h"

int ble_ota_client_init(void);
int ble_ota_client_scan_and_connect(uint32_t timeout_ms);
int ble_ota_client_authenticate_device(void);
int ble_ota_client_start_session(const parsed_manifest_t *manifest);
int ble_ota_client_send_chunk(uint32_t seq, const uint8_t *data, uint16_t len);
int ble_ota_client_finish_session(const parsed_manifest_t *manifest);
int ble_ota_client_wait_for_boot_confirmation(uint32_t timeout_ms);
void ble_ota_client_disconnect(void);
bool ble_ota_client_is_connected(void);

#endif /* BLE_OTA_CLIENT_H */
