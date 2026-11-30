# Secure OTA Firmware-Update Gateway
## Cryptographically Verified Firmware Delivery from a SiWx917 Gateway to an ESP32 Target

**Project version:** V2.0  
**Gateway platform:** Silicon Labs SiWx917 (BRD2605A / SIWG917M111MGTBA)  
**Gateway software:** Zephyr RTOS  
**Target platform:** ESP32 DevKit V1 (ESP32-D0WD-V3 / ESP-IDF)  
**Distribution host:** Laptop-hosted Python HTTP firmware server  
**Wireless links:** Wi-Fi between the server and gateway; Bluetooth Low Energy (BLE) between gateway and target

---

## 1. Executive Summary

The Secure OTA Firmware-Update Gateway is an embedded firmware delivery system designed to transfer application updates from a host computer to an ESP32 target through a dedicated Silicon Labs SiWx917 gateway.

The host computer runs a firmware distribution server that provides a firmware image and its signed release metadata. The SiWx917 gateway connects to the host over Wi-Fi, retrieves the release package, verifies the ECDSA P-256 signature and firmware digest, and transfers the image to the ESP32 over a custom BLE GATT protocol.

The ESP32 receives the firmware in ordered chunks and writes it to an inactive OTA partition. The target performs its own validation before selecting the new image for boot. The design includes anti-rollback checks and ESP-IDF OTA rollback/health-confirmation mechanisms as described in the V2 implementation documentation.

The architecture separates firmware distribution, gateway-side verification and transport, and target-side update handling. This provides a practical embedded-systems demonstration of secure update delivery across heterogeneous platforms.

> **Implementation and validation note:** The project documentation records successful ESP32 and SiWx917 firmware builds and 24 passing host-side automated tests. Physical hardware flashing and end-to-end hardware validation should be reported only for the scenarios actually executed and evidenced in the submitted demonstration logs.

---

## 2. Problem Statement

Embedded devices deployed in industrial, infrastructure, and remote environments need a controlled way to receive firmware updates. Directly relying on an unauthenticated wireless transfer can expose devices to risks such as firmware tampering, unauthorized update attempts, replay or downgrade attempts, and interrupted transfers.

This project addresses those concerns by implementing a gateway-mediated update flow in which release metadata is cryptographically verified, the target is authenticated before transfer, firmware data is transferred in sequenced BLE chunks, and the target stages the update in an inactive OTA partition.

---

## 3. Project Objectives

- Build a Wi-Fi-connected firmware distribution gateway using the Silicon Labs SiWx917.
- Retrieve firmware images and release metadata from a host-side server.
- Verify signed release metadata using ECDSA P-256 and SHA-256.
- Authenticate the intended ESP32 target using a challenge-response mechanism.
- Transfer firmware over BLE using a custom GATT service and sequenced data packets.
- Validate image size, integrity, target identity, and anti-rollback policy.
- Stage firmware in an inactive OTA partition rather than overwriting the active application.
- Support boot-health confirmation and rollback handling through ESP-IDF OTA facilities.

---

## 4. System Architecture

The system contains three main nodes.

### 4.1 Host Firmware Distribution Server

A Python-based server runs on a laptop and hosts the firmware release package. The release tooling generates a P-256 signing key pair, computes the firmware SHA-256 digest, creates canonical release metadata, and signs that metadata.

The server provides the manifest and firmware image to the gateway over the local network. The server is a prototype distribution service; the documented test configuration uses HTTP on port 8080.

### 4.2 Silicon Labs SiWx917 Gateway

The SiWx917 development board runs a Zephyr RTOS application and acts as the update coordinator.

Its responsibilities include:

- Connecting to a Wi-Fi access point and obtaining network configuration.
- Retrieving the manifest and firmware image from the host server.
- Parsing and validating release metadata.
- Verifying the ECDSA P-256 signature using PSA Crypto.
- Checking target identity and version policy.
- Computing/verifying the firmware SHA-256 digest during download.
- Scanning for and connecting to the ESP32 BLE GATT server.
- Performing the target-authentication exchange.
- Sending the update-start command and sequenced firmware chunks.
- Receiving target status notifications and transfer acknowledgements.

### 4.3 ESP32 Target Device

The ESP32 DevKit V1 runs an ESP-IDF application and exposes the BLE OTA GATT service.

Its responsibilities include:

- Advertising the OTA service and accepting the gateway connection.
- Participating in the target authentication exchange.
- Validating the update-start metadata and security-version policy.
- Receiving and validating ordered data chunks.
- Writing firmware to the inactive OTA partition through ESP-IDF OTA APIs.
- Computing a streaming SHA-256 digest and validating the completed image.
- Selecting the new OTA partition for boot after successful validation.
- Using the configured boot-health confirmation and rollback mechanism.

---

## 5. End-to-End Update Workflow

```mermaid
flowchart TD
    A["Release package prepared on host"] --> B["Python firmware server"]
    B -->|"Wi-Fi / HTTP"| C["SiWx917 gateway"]
    C --> D["Parse manifest and validate release metadata"]
    D --> E["ECDSA P-256 signature verification"]
    E --> F["Check target ID and anti-rollback policy"]
    F --> G["Download firmware and verify SHA-256"]
    G --> H["BLE scan, connect and authenticate target"]
    H --> I["Send OTA start command"]
    I --> J["Transfer sequenced firmware chunks"]
    J --> K["ESP32 writes to inactive OTA partition"]
    K --> L["Target validates final image integrity"]
    L --> M["Select new boot partition and reboot"]
    M --> N["Boot health confirmation"]
    N --> O["Confirm new image or rollback"]
```

### Workflow stages

1. **Release preparation:** The firmware image is built and packaged with release metadata.
2. **Manifest retrieval:** The gateway requests the manifest from the host server over Wi-Fi.
3. **Release authentication:** The gateway verifies the signed canonical metadata using its embedded public-key trust anchor.
4. **Policy validation:** The gateway checks the intended target and version policy.
5. **Firmware retrieval:** The gateway downloads the image and validates its SHA-256 digest.
6. **BLE target discovery:** The gateway scans for the ESP32 and connects to its custom GATT service.
7. **Target authentication:** The gateway and target perform the documented nonce-based challenge-response exchange.
8. **Update initialization:** The gateway sends the OTA start command; the target validates the request and prepares the inactive OTA partition.
9. **Chunk transfer:** The gateway sends sequence-numbered data packets. The target validates sequence order, writes accepted data to flash, and reports status.
10. **Final validation and activation:** The target checks the completed image and selects the staged OTA partition.
11. **Boot confirmation:** The new application performs the configured health checks and confirms the image, or the bootloader rollback path is used if confirmation fails.

---

## 6. Security Design

The V2 design applies multiple verification layers rather than relying on the gateway or wireless transport alone.

| Security mechanism | Purpose | Implementation described in V2 |
|---|---|---|
| ECDSA P-256 release signature | Authenticate release metadata | Gateway-side verification using PSA Crypto |
| SHA-256 digest | Detect firmware corruption or modification | Digest validation during download and on the target |
| Target-side release verification | Avoid relying solely on gateway validation | Target-side ECDSA verification using Mbed TLS, as documented for V2 |
| Target challenge-response | Authenticate the intended BLE device | Fresh nonce and HMAC-SHA256 response using a device secret |
| Anti-rollback policy | Reject older security versions | Persistent version counter in ESP32 NVS |
| Inactive OTA partition | Preserve the currently active image during staging | ESP-IDF OTA partition APIs |
| Boot-health confirmation | Avoid permanently accepting an unhealthy update | ESP-IDF rollback support and application confirmation |
| Sequenced BLE chunks | Detect missing, duplicate, or out-of-order packets | Sequence-number validation and status reporting |

### 6.1 Release signing and trust anchors

The documented release flow uses ECDSA over the P-256 curve with SHA-256. The release-signing private key is intended to remain in a controlled signing environment. The gateway and target firmware contain public verification keys as trust anchors.

**Key-management requirement:** Never commit a release-signing private key, device root secret, Wi-Fi password, or other credential to a public repository. Use a fresh key pair for a public demonstration if any private key has been exposed.

### 6.2 Target authentication

The V2 security design describes a 16-byte gateway-generated nonce. The target computes an HMAC-SHA256 response using a configured device secret. The gateway validates the response before proceeding with the firmware transfer.

The project documentation identifies the current device root key as a prototype pre-shared key. Production deployments should provision unique per-device credentials or certificates using a secure provisioning process.

### 6.3 Anti-rollback

The documented prototype uses a persistent security-version counter in ESP32 NVS. The target rejects an update whose security version is below the stored minimum.

The documentation identifies hardware eFuse-backed anti-rollback as a production hardening path. eFuse programming is irreversible and is not part of the documented development workflow.

### 6.4 Transport security

The documented test setup serves releases over local HTTP on port 8080. Cryptographic signature and digest validation provide release authenticity and integrity checks, but HTTP does not encrypt the transport or protect traffic metadata. A production deployment should use HTTPS with certificate validation and a hardened release server.

---

## 7. BLE OTA Protocol

The V2 protocol documentation defines a custom 128-bit BLE service UUID family.

| Attribute | UUID | Purpose |
|---|---|---|
| OTA Service | `5c340001-8d2b-4d92-99e2-9b2f3d6411a0` | OTA service |
| Control characteristic | `5c340002-8d2b-4d92-99e2-9b2f3d6411a0` | Session control commands |
| Data characteristic | `5c340003-8d2b-4d92-99e2-9b2f3d6411a0` | Firmware chunk transfer |
| Status characteristic | `5c340004-8d2b-4d92-99e2-9b2f3d6411a0` | Status and progress notifications |
| Authentication characteristic | `5c340005-8d2b-4d92-99e2-9b2f3d6411a0` | Challenge-response exchange |

The documented data packet contains:

- A 32-bit sequence number.
- A 16-bit payload length.
- Up to 238 bytes of firmware payload.

The protocol uses sequence validation and target status reporting to identify missing, duplicate, or invalid chunks. The documented transfer configuration is based on an ATT MTU of 247 bytes.

---

## 8. Hardware and Software Platform

### Hardware

| Platform | Role |
|---|---|
| Silicon Labs SiWx917 Dev Kit — BRD2605A / SIWG917M111MGTBA | Wi-Fi/BLE update gateway |
| ESP32 DevKit V1 — ESP32-D0WD-V3 | Firmware update target |
| Windows laptop | Firmware build host and distribution server |

### Software and toolchains

| Software | Role |
|---|---|
| Zephyr RTOS | SiWx917 gateway firmware |
| Silicon Labs SiWx917 platform support | Gateway Wi-Fi and BLE connectivity |
| ESP-IDF v5.5.5 | ESP32 target firmware |
| PSA Crypto | Gateway-side cryptographic verification |
| Mbed TLS | Target-side cryptographic and hash operations |
| Python 3 | Firmware server, release tooling, and host-side tests |
| Python `cryptography` package | ECDSA P-256 release signing and verification tooling |

The project records a Zephyr/Silicon Labs workspace based on the `zephyr-silabs` manifest version `v2026.6.0`, Zephyr 4.4.1, and West 1.5.0. Refer to the build records and local toolchain configuration for the exact environment used for a reproduction.

---

## 9. Repository Structure

The source archive is organized into the following major areas:

```text
secure-ota-update-gateway/
├── README.md
├── DEMO_GUIDE.md
├── docs/
│   ├── BUILD_INSTRUCTIONS.md
│   ├── DECISIONS.md
│   ├── FLASH_AND_TEST_INSTRUCTIONS.md
│   ├── IMPLEMENTATION_STATUS.md
│   ├── KEY_MANAGEMENT.md
│   ├── KNOWN_LIMITATIONS.md
│   ├── OTA_STATE_MACHINE.md
│   ├── PROTOCOL_SPECIFICATION.md
│   ├── SECURITY_DESIGN.md
│   ├── TEST_PLAN.md
│   ├── TEST_RESULTS.md
│   ├── THREAT_MODEL.md
│   ├── V1_BASELINE.md
│   ├── V2_ARCHITECTURE.md
│   └── V2_RELEASE_NOTES.md
├── esp32_project/
│   └── main/
│       ├── SecureOTA_ESP32.c
│       ├── ota_protocol.h
│       ├── ota_security.c
│       ├── ota_service.c
│       └── ota_storage.c
├── firmware_server/
│   ├── server.py
│   ├── generate_keys_and_manifest.py
│   └── firmware/
├── gateway_source/
│   └── src/
│       ├── main.c
│       ├── ble_ota_client.c
│       ├── firmware_client.c
│       ├── manifest_verify.c
│       └── wifi_manager.c
└── tests/
    ├── test_ble_protocol.py
    └── test_manifest_crypto.py
```

This is a logical overview of the source components. Local build output, generated binaries, credentials, backups, and vendor firmware blobs should be managed separately and should not be committed by default.

---

## 10. Build and Test Evidence

The project’s `docs/TEST_RESULTS.md` records the following results for the V2 test environment dated 15 October 2026.

### 10.1 Host-side automated tests

- **Total tests:** 24
- **Result recorded:** 24 passed
- **Test modules:** `test_manifest_crypto.py` and `test_ble_protocol.py`

The recorded test coverage includes:

- Valid and invalid release signatures.
- Modified signed data and incorrect public keys.
- Malformed metadata and unsupported algorithms.
- Target identifier and hardware revision mismatch.
- Image length and digest mismatch.
- Anti-rollback rejection.
- Correct, missing, duplicate, and out-of-order BLE chunk sequences.
- Oversized payload and buffer-overrun rejection.
- Premature finish and session-abort handling.

To run the tests from the repository root in an environment with the required Python dependencies:

```powershell
python -m unittest discover -s tests -p "test_*.py" -v
```

### 10.2 Firmware build results recorded in project documentation

| Build target | Toolchain | Result recorded |
|---|---|---|
| ESP32 target firmware | ESP-IDF v5.5.5 | Build passed; binary approximately 595 KB in the V2 test record |
| SiWx917 gateway firmware | Zephyr RTOS / Silicon Labs toolchain | Build passed; gateway image and memory usage recorded in `docs/TEST_RESULTS.md` |

These are results reported by the included project test documentation; they are not a fresh build performed by this README.

### 10.3 Hardware verification

The repository includes a manual flash and demonstration guide. The test-results document states that physical flashing was not performed autonomously and provides manual hardware test procedures. The demo guide also records a successful demonstration sequence and expected serial-console observations.

For a company demonstration, retain the actual gateway and ESP32 serial logs, firmware version before and after update, manifest verification result, final digest result, and boot-partition/boot-confirmation evidence. Clearly distinguish tests executed on hardware from host-side automated tests.

---

## 11. Known Limitations and Production Considerations

The project documentation identifies the following limitations and hardening requirements:

1. **Prototype device secret:** The current design uses a configured default pre-shared device key. Production systems should use unique per-device secrets or certificates.
2. **NVS anti-rollback:** An attacker with physical flash access may be able to erase NVS. Hardware-backed anti-rollback requires a carefully planned eFuse provisioning process.
3. **HTTP distribution:** The test server uses HTTP on a local network. Production deployments should use HTTPS with certificate validation.
4. **BLE throughput:** The documented payload is limited to 238 bytes per chunk for the configured MTU. The project estimates approximately 15–25 KB/s under its stated 1M PHY conditions; actual throughput depends on connection and radio conditions.
5. **Hardware qualification:** The prototype requires broader testing across target hardware revisions, power-loss conditions, RF interference, and repeated update cycles.
6. **Secure boot and key protection:** Production deployment requires a defined secure-boot configuration, protected trust anchors, signing-key custody, provisioning, revocation, and recovery strategy.
7. **End-to-end confirmation:** The target's boot and health-confirmation result must be observed and recorded; a gateway transfer-complete message alone is not sufficient evidence that the new firmware booted successfully.

This project is an engineering prototype and is not represented as a certified production OTA security product.

---

## 12. Demonstration Procedure

Use the detailed instructions in [`DEMO_GUIDE.md`](DEMO_GUIDE.md) and [`docs/FLASH_AND_TEST_INSTRUCTIONS.md`](docs/FLASH_AND_TEST_INSTRUCTIONS.md).

At a high level, the demonstration consists of:

1. Prepare the ESP32 with the documented baseline firmware.
2. Connect the laptop, SiWx917 gateway, and ESP32 to the required test setup.
3. Start the laptop firmware distribution server.
4. Confirm that the gateway is configured to reach the current laptop IP address.
5. Start the gateway and target serial monitors.
6. Observe Wi-Fi connection and manifest retrieval.
7. Verify the ECDSA P-256 manifest-authentication result.
8. Observe BLE target discovery and authentication.
9. Observe chunk transfer, target-side digest validation, and OTA partition activation.
10. Confirm the ESP32 rebooted into the expected firmware version and record its serial output.

**Safety note:** Flashing commands modify physical device firmware. Review the board, port, build directory, and image version before executing any flash command. Do not use a newer update payload as the initial baseline image.

---

## 13. Future Enhancements

Potential next steps for a production-oriented version include:

- HTTPS with certificate validation and server identity management.
- Unique per-device credentials and secure provisioning.
- Hardware-backed anti-rollback and protected key storage.
- Secure Boot V2 configuration and flash-encryption assessment.
- Gateway-side update audit logs and fleet management.
- Resume/recovery support for interrupted transfers.
- Broader fault-injection, power-loss, RF-interference, and long-duration testing.
- Automated hardware-in-the-loop test coverage.
- Signed release revocation and key-rotation workflows.

---

## 14. Conclusion

The Secure OTA Firmware-Update Gateway demonstrates a multi-platform embedded update architecture that combines a Python-based release server, a Silicon Labs SiWx917 Zephyr gateway, and an ESP32 ESP-IDF target.

Its V2 design brings together signed release metadata, ECDSA P-256 verification, SHA-256 integrity checking, BLE target authentication, sequenced firmware transfer, inactive-partition staging, anti-rollback policy, and boot-health rollback handling.

The project provides a foundation for further work in embedded device security, secure firmware distribution, wireless protocols, RTOS-based gateway development, and resilient OTA update systems.

---

## License and Third-Party Notices

Add the license selected by the project owner as a root-level `LICENSE` file. Do not assume that all vendor SDKs, board-support packages, firmware blobs, or third-party components in the development environment are covered by the project's license. Preserve their original license and attribution notices.

