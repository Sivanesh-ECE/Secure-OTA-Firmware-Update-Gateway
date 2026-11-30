# Engineering Decisions Log (ADR)

## ADR-001: 128-bit Collision-Resistant BLE UUIDs
- **Context:** V1 used 16-bit UUIDs (`0xFE00`, `0xFE01`, `0xFE02`, `0xFE03`), which conflict with Bluetooth SIG registered member services and lack unique namespace isolation.
- **Decision:** Migrate to a dedicated 128-bit UUID base for the Secure OTA Gateway V2.0:
  - Base UUID: `5c34xxxx-8d2b-4d92-99e2-9b2f3d6411a0`
  - Service UUID: `5c340001-8d2b-4d92-99e2-9b2f3d6411a0`
  - Control Characteristic: `5c340002-8d2b-4d92-99e2-9b2f3d6411a0` (Write / Encrypted)
  - Data Characteristic: `5c340003-8d2b-4d92-99e2-9b2f3d6411a0` (Write Without Response / High Throughput)
  - Status Characteristic: `5c340004-8d2b-4d92-99e2-9b2f3d6411a0` (Notify / CCCD)
  - Auth/Challenge Characteristic: `5c340005-8d2b-4d92-99e2-9b2f3d6411a0` (Read/Write / Challenge-Response)
- **Status:** Accepted.

## ADR-002: Dual-Layer Cryptographic Verification (Target-Side Autonomy)
- **Context:** In V1, the ESP32 accepted an incoming start command and wrote binary chunks relying solely on the SHA-256 hash sent by the gateway. A compromised gateway could flash malicious binaries.
- **Decision:** The ESP32 must independently verify the digital signature of the release. The release package contains an ECDSA P-256 signature generated over the firmware image digest, target ID, and anti-rollback security version. The ESP32 embeds the release public key (`target_ec_public_key.h`) and verifies the signature using Mbed TLS before activating the image for boot.
- **Status:** Accepted.

## ADR-003: Rollback & Health Check Activation
- **Context:** In V1 `sdkconfig`, `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` was not enabled, and the ESP32 did not call `esp_ota_mark_app_valid_cancel_rollback()`. An unbootable image would permanently brick the device.
- **Decision:** Enable `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` in `sdkconfig`. Upon booting a new image, the ESP32 performs a system self-diagnostic. Only if the health check passes does it call `esp_ota_mark_app_valid_cancel_rollback()`. If the board crashes or watchdog expires before confirmation, the ESP-IDF 2nd stage bootloader automatically rolls back to the previous partition.
- **Status:** Accepted.

## ADR-004: Mutual Device Authentication Protocol
- **Context:** In V1, the gateway scanned for any device advertising `SecureOTA` or falling back to a hardcoded MAC address. An attacker could spoof the BLE name and hijack the update sequence.
- **Decision:** Implement a challenge-response protocol prior to `OTA_CMD_START_SESSION`. The gateway sends a 16-byte fresh nonce $N_g$. The ESP32 replies with HMAC-SHA256($N_g$, $K_{dev}$) and its device unique identifier. The gateway verifies the response before initiating firmware transmission.
- **Status:** Accepted.
