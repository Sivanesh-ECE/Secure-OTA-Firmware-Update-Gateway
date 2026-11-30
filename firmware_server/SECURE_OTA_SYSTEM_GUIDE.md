# Secure OTA Firmware-Update Gateway — Complete Architecture & Operational Guide

## System Overview

The **Secure OTA Firmware-Update Gateway** implements an end-to-end secure firmware delivery pipeline across three system tiers:

```
  +-----------------------+               +----------------------------+               +-------------------------+
  | Windows Laptop Server | -- Wi-Fi/HTTP | SiWx917 Gateway (Zephyr)   | -- BLE GATT   | ESP32 DevKit V1 Target  |
  | - Firmware Binaries   | ------------> | - ECDSA P-256 Auth         | ------------> | - Dual OTA Partitions   |
  | - Signed Manifests    |               | - SHA-256 Stream Hash      |               | - Chunk Integrity Check |
  | - Key Provisioning    |               | - BLE Central / GATT Client|               | - Auto Boot & Reboot    |
  +-----------------------+               +----------------------------+               +-------------------------+
```

---

## 1. Authoritative Architecture & Data Flow

1. **Laptop Firmware Server**:
   - Hosts compiled ESP32 firmware binaries (`esp32_app.bin`).
   - Generates ECDSA secp256r1 (P-256) key pairs.
   - Signs canonical manifest metadata (`<target>:<version>:<size>:<sha256>`).
   - Serves `manifest.json` and `firmware.bin` over HTTP on local network interface.

2. **SiWx917 Secure OTA Gateway (Zephyr RTOS)**:
   - Connects to Wi-Fi access point via native SiWx917 Wi-Fi stack.
   - Obtains IP via DHCP and queries laptop HTTP server.
   - Parses `manifest.json` and verifies ECDSA P-256 signature using embedded public key (`ec_public_key.h`) via PSA Crypto.
   - Validates anti-rollback version policy (`version >= min_allowed_version`) and target identity (`ESP32_DEVKIT_V1`).
   - Downloads `firmware.bin` and verifies full SHA-256 hash on-the-fly.
   - Scans for BLE target (`SecureOTA_ESP32`) and connects as GATT Central.
   - Discovers custom OTA Service (`0xFE00`) and characteristics (`0xFE01` Control, `0xFE02` Data, `0xFE03` Status).
   - Negotiates ATT MTU 247 and streams 238-byte sequence-numbered chunks over BLE.
   - Receives target status notifications and handshakes final image activation.

3. **ESP32 DevKit V1 Target Device (ESP-IDF 5.5.5)**:
   - Configured with 4MB SPI Flash and dual 1MB OTA partitions (`ota_0` and `ota_1`).
   - Advertises custom GATT OTA service and handles GATT writes in background FreeRTOS worker task.
   - Enforces anti-rollback minimum version check and target identity verification.
   - Writes incoming chunks to inactive OTA partition via `esp_ota_begin()` and `esp_ota_write()`.
   - Computes hardware/MbedTLS SHA-256 hash of written image.
   - Finalizes image format verification (`esp_ota_end()`) and selects updated boot partition (`esp_ota_set_boot_partition()`).
   - Reboots into updated application (`esp_restart()`).

---

## 2. Protocol and Security Contract

### Manifest Schema (`manifest.json`)
```json
{
    "target": "ESP32_DEVKIT_V1",
    "version": 2,
    "version_str": "2.0.0",
    "size": 714976,
    "sha256": "8817fd65503507918e1d29ad4d1ec64f0cccf849f4ae8cb6aef23319000b32b3",
    "download_url": "/firmware/esp32_app.bin",
    "canonical_str": "ESP32_DEVKIT_V1:2:714976:8817fd65503507918e1d29ad4d1ec64f0cccf849f4ae8cb6aef23319000b32b3",
    "signature": "304502200e375780d2c44db544d590c0dae21b4a2d09ee22f8d2806d00185bb5c7b193040221009114e6d4639d3c2153c012071abbd39c04fd3f839d780fea81d99f2d139292b3",
    "signature_raw": "0e375780d2c44db544d590c0dae21b4a2d09ee22f8d2806d00185bb5c7b193049114e6d4639d3c2153c012071abbd39c04fd3f839d780fea81d99f2d139292b3"
}
```

### BLE GATT OTA Protocol Layout
- **Service UUID**: `0xFE00`
- **Control Characteristic**: `0xFE01` (Write, Write without response)
- **Data Characteristic**: `0xFE02` (Write without response)
- **Status Characteristic**: `0xFE03` (Notify)

#### Commands (`0xFE01`)
1. **`OTA_CMD_START_SESSION` (`0x01`)**:
   - `protocol_version` (1B)
   - `image_size` (4B uint32_t)
   - `version` (4B uint32_t)
   - `sha256` (32B)
   - `target_id` (16B char array "ESP32_DEVKIT_V1")
2. **`OTA_CMD_FINISH_SESSION` (`0x02`)**:
   - `total_written` (4B uint32_t)
   - `sha256` (32B)
3. **`OTA_CMD_ABORT_SESSION` (`0x03`)**:
   - `reason` (1B)

#### Data Packet Layout (`0xFE02`)
- `seq_num` (4B uint32_t)
- `data_len` (2B uint16_t)
- `payload` (up to 238B)

#### Status Notification Layout (`0xFE03`)
- `status` (1B: `0x00` OK, `0x01` Auth Fail, `0x02` Invalid Size, `0x03` Rollback, `0x04` Write Fail, `0x05` Hash Mismatch, `0x06` Out of Sequence)
- `received_bytes` (4B uint32_t)
- `next_expected_seq` (4B uint32_t)

---

## 3. Step-by-Step Command Execution Guide

### Step A: Open ESP-IDF Environment & Build ESP32 Firmware
```powershell
# Open ESP-IDF Environment
. C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1

# Navigate to ESP32 project directory
cd C:\ESPProjects\SecureOTA_ESP32

# Clean and build ESP32 firmware
idf.py build
```

### Step B: Copy Binary, Generate Keys, and Sign Release Manifest
```powershell
# Copy generated binary to server workspace
copy C:\ESPProjects\SecureOTA_ESP32\build\SecureOTA_ESP32.bin C:\firmware_server\firmware\esp32_app.bin -Force

# Generate ECDSA P-256 keys, update ec_public_key.h, and sign manifest for Version 2
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" C:\firmware_server\generate_keys_and_manifest.py 2
```

### Step C: Start Laptop HTTP Firmware Server
```powershell
# Start HTTP server on port 8080
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" C:\firmware_server\server.py --port 8080
```

### Step D: Build SiWx917 Gateway Firmware
```powershell
# Activate Zephyr virtualenv
& "C:\zephyrproject\.venv\Scripts\Activate.ps1"

# Navigate to Gateway application directory
cd C:\zephyrproject\apps\secure_ota_gateway

# Build gateway application for BRD2605A board
west build -b siwx917_dk2605a/siwg917m111mgtba C:\zephyrproject\apps\secure_ota_gateway -d C:\zephyrproject\build\secure_ota_gateway
```

### Step E: Hardware Flashing Commands
```powershell
# Flash ESP32 target over USB (replace COMx with actual serial port)
idf.py -p COM3 flash

# Flash SiWx917 Gateway via West / J-Link
west flash -d C:\zephyrproject\build\secure_ota_gateway
```

---

## 4. Final Completion & Verification Summary

### Implemented Source Features
- [x] Python HTTP Firmware Server with logging, byte streaming, and configurable host/port.
- [x] Key Generation Utility generating ECDSA P-256 keypairs, C public key headers, and raw 64B SEC1 signatures.
- [x] ESP32 dual OTA partition handling, flash capacity correction to 4MB, and boot partition activation.
- [x] ESP32 custom GATT BLE OTA service with background FreeRTOS worker queue and status notifications.
- [x] SiWx917 Zephyr Wi-Fi manager with native Silabs driver support, DHCP IP acquisition, and link state recovery.
- [x] SiWx917 Zephyr HTTP client with socket streaming and real-time SHA-256 hash calculation.
- [x] SiWx917 PSA Crypto ECDSA P-256 digital signature verification engine.
- [x] SiWx917 BLE Central and GATT Client with active target scanning, MTU negotiation, and chunked transfer.

### Verified Builds
- **ESP32 Target App**: Built successfully with zero errors. Binary size: 714,976 bytes (32% free in 1MB OTA partition).
- **SiWx917 Gateway App**: Built successfully with zero errors/warnings. Image size: 238 KB Flash (11.6% used), 234 KB RAM (71.7% used).
- **Python KeyGen & Server**: Tested and self-verified with 100% signature check pass.

### Remaining Hardware-Dependent Execution Steps
1. Connect physical laptop to Wi-Fi AP (`SecureOTA_AP`).
2. Flash ESP32 target and SiWx917 gateway boards using provided `idf.py flash` and `west flash` commands.
3. Observe gateway logs over serial UART console to verify real-time Wi-Fi connection, HTTP manifest download, ECDSA verification, BLE discovery, and firmware update completion.
