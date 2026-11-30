# Version 2.0 Security Threat Model

## 1. System Assets & Security Goals
- **ESP32 Executable Flash (ota_0 / ota_1):** Prevent arbitrary code execution, tampering, unauthorized writes.
- **Gateway Trust Anchor:** Prevent malicious key replacement or manifest spoofing.
- **OTA State & Anti-Rollback Counter:** Prevent downgrade to older vulnerable firmware versions.
- **Target Cryptographic Identity:** Prevent rogue device impersonation and MITM spoofing.
- **Firmware Confidentiality & Authenticity:** Guarantee authenticity, integrity, and non-repudiation.

## 2. Threat Analysis (STRIDE)

| Threat Category | Threat Description | V1 Status | V2 Mitigation Strategy |
| :--- | :--- | :--- | :--- |
| **Spoofing (Target Identity)** | Rogue device advertises `"SecureOTA_ESP32"` or spoofs MAC address to siphon firmware or stall gateway. | VULNERABLE: Accepted on name prefix or MAC string. | Cryptographic challenge-response handshake; gateway challenges device with random nonce $N_g$; device signs or generates HMAC using pre-shared/device secret. |
| **Tampering (Firmware Image)** | Malicious gateway or network attacker modifies binary chunks in transit. | PARTIAL: Gateway checked SHA-256; Target only checked SHA-256 against start cmd. | Target-side ECDSA P-256 digital signature verification directly over firmware image / release header before committing boot partition. |
| **Repudiation / Rollback** | Attacker replays signed older firmware version containing known CVEs. | PARTIAL: Basic integer version check in NVS. | Monotonic anti-rollback counter stored in persistent flash/eFuse. ESP32 rejects any image with `security_version < active_min_version`. |
| **Information Disclosure** | Passive eavesdropping on BLE RF link. | OPEN: Plaintext BLE transfers. | Authenticated pairing/bonding (LE Secure Connections) where supported; firmware hash & payload transport security. |
| **Denial of Service (DoS)** | Interrupted BLE connection or incomplete transfer leaves device bricked. | MITIGATED: Storage partitions are dual-bank. | Dual-bank OTA with inactive partition isolation + ESP-IDF bootloader rollback. Working image is untouched until new image boot is verified. |
| **Elevation of Privilege** | Buggy update causes crash loop or boot panic. | VULNERABLE: `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` was disabled in V1! | Enable ESP-IDF automatic rollback. Target runs self-test diagnostics upon boot. If failed, hardware watchdog reverts to previous stable partition. |

## 3. Trust Boundaries & Assumptions
1. **Release Signer:** Located on an offline, air-gapped or secure build server. Holds the ECDSA P-256 release private key (`private_key.pem`).
2. **Gateway (Untrusted Transport Node):** Even if the gateway is physically seized or firmware extracted, the private release signing key is not present on the gateway. The gateway only contains public verification anchors.
3. **Target Device (ESP32):** Contains the Target Verification Public Key embedded in its read-only text segment. Does not trust any start command or manifest without verifying digital signatures.
