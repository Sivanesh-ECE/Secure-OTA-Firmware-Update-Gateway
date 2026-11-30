# Release Notes: Secure OTA Firmware-Update Gateway V2.0

**Release Date:** 2026-10-15  
**Baseline Version:** 1.0.0  
**Target Architecture Version:** 2.0.0  
**Status:** Validated Build & Automated Unit Test Passed  

---

## What's New in Version 2.0

### Cryptographic Security & Autonomy
- **Zero-Trust Target Architecture:** Target ESP32 independently authenticates incoming firmware images with its own embedded ECDSA P-256 public key (`target_ec_public_key.h`) via Mbed TLS before accepting any boot partition changes.
- **Deterministic Canonical Manifest:** Replaced fragile JSON text parsing with a deterministic canonical payload format (`OTA_V2:<target>:<app_ver>:<sec_ver>:<size>:<sha256>:<key_id>`).
- **Cryptographic Mutual Authentication:** Added 16-byte nonce challenge-response handshake (`OTA_CMD_AUTH_CHALLENGE`) to verify physical target identity before sending firmware data.
- **128-bit Collision-Resistant BLE UUIDs:** Migrated from proprietary 16-bit UUIDs (`0xFE00` range) to dedicated 128-bit UUIDs (`5c34xxxx-8d2b-4d92-99e2-9b2f3d6411a0`).

### Robustness & Fault Tolerance
- **Automated Bootloader Rollback:** Enabled `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`. Unverified or crashing firmware reverts automatically to the operational partition.
- **Boot Health Self-Diagnostics:** Post-boot sanity checks confirm system stability before calling `esp_ota_mark_app_valid_cancel_rollback()`.
- **Anti-Rollback Counter:** Monotonic persistent security counter enforces rejection of older vulnerable firmware versions.
- **Enhanced BLE Flow Control:** Strict monotonic sequence tracking, duplicate rejection, and windowed acknowledgments.

### Observability & Tooling
- **Real-Time Throughput Logging:** Calculates transfer rate in KB/s and tracks duration in milliseconds.
- **Automated Host Test Suite:** Comprehensive test matrix covering 24 negative and positive validation scenarios.
