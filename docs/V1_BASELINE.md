# Version 1.0 Baseline Inventory & Gap Analysis

**Date:** 2026-10-15  
**Author:** Embedded Systems Architecture & Security Lead  
**Scope:** Secure OTA Firmware-Update Gateway (Silicon Labs SiWx917 Gateway <-> ESP32 DevKit V1 Target)

---

## 1. Environment & Toolchain Baseline

### Gateway (SiWx917)
- **Board:** Silicon Labs BRD2605A / SIWG917M111MGTBA (`siwx917_dk2605a/siwg917m111mgtba`)
- **RTOS / Workspace:** Zephyr RTOS workspace at `C:\zephyrproject` (manifest `zephyr-silabs` at commit `v2026.6.0` / Zephyr ~4.4.1 base)
- **Python venv:** `C:\zephyrproject\.venv` (West v1.5.0, Python 3.12.10)
- **Crypto Subsystem:** PSA Crypto (`tf-psa-crypto` module / Mbed TLS backend)
- **Build Status:** Verified clean build via `west build -p auto -b siwx917_dk2605a/siwg917m111mgtba apps\secure_ota_gateway` (FLASH: 241,712 B / 11.76%, RAM: 165,056 B / 50.53%)

### Target (ESP32)
- **Chip:** ESP32 DevKit V1 (ESP32-D0WDQ6-V3 / WROOM-32 class, dual-core Xtensa LX6)
- **SDK:** ESP-IDF v5.5.5 at `C:\esp\v5.5.5\esp-idf`
- **Python venv:** `C:\Espressif\tools\python\v5.5.5\venv` (esptool v4.12.0, Python 3.12.10)
- **Partition Table:** Two OTA partitions (`partitions_two_ota.csv`):
  - `ota_0` (app, 0x100000 / 1 MB)
  - `ota_1` (app, 0x100000 / 1 MB)
  - `otadata` (ota_data, 0x2000 / 8 KB at 0xd000)
- **Build Status:** Verified clean build via `idf.py build` in `C:\ESPProjects\SecureOTA_ESP32` (binary size: 0xaeef0 / ~714 KB)

### Release Server & Host Tools
- **Server:** Python-based HTTP server (`server.py`) listening on configurable port (default 8080)
- **Key Generation & Signing:** `generate_keys_and_manifest.py` using `cryptography` Python package (ECDSA P-256 SECP256R1, SHA-256)

---

## 2. Source-Verified Architecture vs Claims

| Subsystem / Feature | V1 Baseline Implementation Status | Verification Method | Identified Architectural Gap |
| :--- | :--- | :--- | :--- |
| **Release Signing** | ECDSA P-256 over canonical string `target:version:size:sha256` | Source verified (`generate_keys_and_manifest.py`) | Signed string contains minimal metadata; does not sign image directly; does not include anti-rollback security epoch or key ID. |
| **Gateway Manifest Verification** | Gateway imports raw P-256 key into PSA Crypto, parses JSON, verifies canonical string | Source verified (`manifest_verify.c`) | Gateway parses JSON with basic substring parser before verification; vulnerable to canonicalization and injection. |
| **Target Firmware Authentication** | **Target only validates SHA-256 against start command**. No public key or signature verification on ESP32! | Source verified (`ota_security.c`) | **CRITICAL GAP**: Target trusts gateway blindly. Anyone speaking BLE protocol can push arbitrary code with matching hash. |
| **BLE UUIDs** | 16-bit UUIDs (`0xFE00`, `0xFE01`, `0xFE02`, `0xFE03`) | Source verified (`ota_protocol.h`) | Not collision-resistant; violates SIG guidelines for proprietary services. Must migrate to 128-bit UUIDs. |
| **BLE Link Security** | Unauthenticated, no pairing/bonding, plaintext GAP/GATT | Source verified (`ota_service.c`, `ble_ota_client.c`) | Prone to eavesdropping, MitM, and unauthorized injection. |
| **Device Authentication** | Gateway accepts target matching prefix `"SecureOTA"` or fallback MAC | Source verified (`ble_ota_client.c`) | Zero cryptographic identity; vulnerable to rogue device spoofing. |
| **OTA Rollback & Health Check** | Disabled in `sdkconfig` (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` not set). No `esp_ota_mark_app_valid_cancel_rollback()`. | Source verified (`sdkconfig`, `SecureOTA_ESP32.c`) | If a bad image boots and crashes, board is permanently bricked in the field with no automated fallback. |
| **Anti-rollback** | Monotonic integer stored in ESP32 NVS (`ota_sec` namespace) and manifest check | Source verified (`ota_security.c`) | NVS counter not tied to hardware security counter; no Secure Boot V2 eFuse protection. |
| **Gateway Flow Control & ACK** | Chunked write with 5ms sleep; infrequent ACK check every 16 chunks | Source verified (`firmware_client.c`, `ota_service.c`) | Risk of BLE buffer overflow or silent packet drop on lossy channels. |
| **Boot Confirmation** | Gateway prints "COMPLETE" immediately after sending finish packet | Source verified (`main.c`) | Gateway never verifies if ESP32 successfully booted into the new image. |

---

## 3. Detailed Component Inventory

### Gateway Files
- `src/main.c`: Top-level state machine (`STATE_IDLE` -> `STATE_CONNECTING_WIFI` -> `STATE_FETCHING_MANIFEST` -> `STATE_VERIFYING_MANIFEST` -> `STATE_DISCOVERING_ESP32` -> `STATE_TRANSFERRING_FIRMWARE` -> `STATE_DOWNLOADING_FIRMWARE` -> `STATE_UPDATE_COMPLETE`).
- `src/ble_ota_client.c` / `ble_ota_client.h`: Zephyr Bluetooth LE central client. Handles discovery, MTU negotiation (ATT MTU 247), chunk transmission, notifications.
- `src/firmware_client.c` / `firmware_client.h`: Socket-based HTTP client. Fetches `manifest.json`, downloads image, streams chunks to BLE.
- `src/manifest_verify.c` / `manifest_verify.h`: PSA Crypto ECDSA P-256 verification of manifest canonical string.
- `src/wifi_manager.c` / `wifi_manager.h`: SiWx917 Wi-Fi connection manager.
- `src/ec_public_key.h`: Gateway trust anchor (raw 65-byte uncompressed public key point).
- `src/ota_protocol.h`: Wire protocol definitions, command structs, status codes.

### ESP32 Target Files
- `main/SecureOTA_ESP32.c`: Application entry point. Initializes NVS, logs partition info, initializes OTA service.
- `main/ota_service.c` / `ota_service.h`: ESP-IDF BLE GATT server (Bluedroid). Handles control and data characteristics, worker task queue.
- `main/ota_storage.c` / `ota_storage.h`: Wraps ESP-IDF OTA API (`esp_ota_begin`, `esp_ota_write`, `esp_ota_end`, `esp_ota_set_boot_partition`).
- `main/ota_security.c` / `ota_security.h`: Mbed TLS SHA-256 streaming hash context, NVS anti-rollback counter.
- `main/ota_protocol.h`: Target-side replica of wire protocol structs.

### Server & Tools
- `server.py`: Standard Python `http.server` serving `/manifest.json`, `/manifest.sig`, `/firmware/<file>`.
- `generate_keys_and_manifest.py`: Generates P-256 keys, computes image SHA-256, signs canonical metadata string, generates `ec_public_key.h`.
