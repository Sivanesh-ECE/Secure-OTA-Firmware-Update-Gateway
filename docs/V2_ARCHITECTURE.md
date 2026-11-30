# Version 2.0 Secure OTA System Architecture

## 1. System Overview

Version 2.0 introduces end-to-end cryptographic integrity, mutual device authentication, resilient BLE flow control, automated boot-health rollback, and explicit post-boot verification.

```mermaid
sequenceDiagram
    autonumber
    participant S as Firmware Release Server (PC / HTTPS)
    participant G as Gateway (Silicon Labs SiWx917 / Zephyr RTOS)
    participant T as Target Device (ESP32 DevKit V1 / ESP-IDF)

    Note over S,T: PHASE 1: Authenticated Release Distribution
    G->>S: GET /manifest.json (Size bounded <= 2048 B)
    S-->>G: Signed Manifest (Payload + ECDSA P-256 Sig)
    Note over G: Verify Gateway Trust Anchor (ECDSA P-256 over Canonical Payload)<br/>Verify Target ID, Min Version & Digest

    Note over G,T: PHASE 2: Mutual Authentication & BLE Pairing
    G->>T: BLE Scan & Connect (128-bit UUID Service)
    G->>T: Session Auth Challenge (Gateway Nonce N_g)
    T-->>G: Device Response (HMAC / Signature over N_g with Device Secret)
    Note over G: Authenticate Target Identity & Generate Session Token

    Note over G,T: PHASE 3: Target-Side Release Authorization
    G->>T: OTA_CMD_START_SESSION (Image Size, Target Ver, SHA-256, Target Signature)
    Note over T: Target verifies Target Verification Key (ECDSA P-256 / Ed25519)<br/>Checks Anti-Rollback Counter against NVS / eFuse<br/>Erases next inactive OTA partition
    T-->>G: OTA_STATUS_OK (Ready for Transfer)

    Note over G,T: PHASE 4: Reliable Chunk Streaming & Flow Control
    loop For each chunk (up to 238 bytes)
        G->>S: Stream HTTP chunk
        S-->>G: Firmware Data
        G->>T: OTA_DATA_CHUNK (seq_num, len, payload)
        Note over T: Verify seq_num == expected<br/>Stream Mbed TLS SHA-256<br/>Write to inactive partition
        opt Every N chunks or Window boundary
            T-->>G: OTA_STATUS_ACK (received_bytes, next_expected_seq)
        end
    end

    Note over G,T: PHASE 5: Integrity Verification & Boot Activation
    G->>T: OTA_CMD_FINISH_SESSION (total_written, final SHA-256)
    Note over T: Verify final SHA-256 digest<br/>Verify complete image signature<br/>esp_ota_set_boot_partition(inactive)<br/>Set state to OTA_PENDING_BOOT
    T-->>G: OTA_STATUS_UPDATE_STAGED
    T->>T: Scheduled Reboot (esp_restart)

    Note over G,T: PHASE 6: Post-Boot Health Confirmation & Rollback
    T->>T: ESP32 Boots New Partition
    alt Boot & Health Check Pass (Self-Diagnostic OK)
        T->>T: esp_ota_mark_app_valid_cancel_rollback()<br/>Commit Anti-Rollback Counter to NVS
        T->>G: BLE Reconnect & Advertise Status: OTA_STATUS_BOOT_CONFIRMED
        Note over G: Log Final Audit Event: UPDATE_CONFIRMED (Success)
    else Crash / Watchdog Timeout / Health Check Fails
        T->>T: Bootloader detects unconfirmed image -> Rolls back to previous partition!
        T->>G: BLE Reconnect & Advertise Status: OTA_STATUS_ROLLBACK_OCCURRED
        Note over G: Log Final Audit Event: UPDATE_ROLLED_BACK (Failure)
    end
```

---

## 2. Security Boundaries & Threat Invariants

1. **Target Independence:** The ESP32 does not trust the gateway. Even if the gateway is fully compromised, an attacker cannot flash unsigned firmware onto the ESP32.
2. **Release Authenticity:** All firmware releases are cryptographically signed at rest by an offline release-signing private key. Public keys embedded in firmware are verify-only trust anchors.
3. **Anti-Rollback Guarantee:** Monotonic security version checks prevent downgrade attacks on both gateway and target.
4. **Collision-Resistant Namespaces:** All BLE services and characteristics use 128-bit UUIDs based on RFC 4122.
5. **No Blind Trust in Advertising:** ESP32 devices authenticate through a challenge-response handshake bound to device hardware identity.
6. **Automatic Rollback:** Unhealthy firmware images that fail to boot or crash within diagnostic time automatically revert to the active golden image via ESP-IDF OTA rollback logic.
