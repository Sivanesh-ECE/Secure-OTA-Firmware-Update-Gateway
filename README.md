# Secure OTA Firmware-Update Gateway V2.0

Comprehensive Embedded Firmware Update Security Architecture connecting a **Silicon Labs SiWx917** Gateway (Zephyr RTOS) and an **ESP32 DevKit V1** Target (ESP-IDF) over Bluetooth Low Energy with Laptop-Hosted Firmware Distribution.

---

## 1. System Architecture & Threat Model

```mermaid
flowchart LR
    subgraph Server ["Release Distribution Server (PC)"]
        RelSigner["Release Signer (ECDSA P-256)"]
        ServerBin["esp32_app.bin (v2.0.0)"]
        Manifest["manifest.json + manifest.sig"]
    end

    subgraph Gateway ["Gateway: Silicon Labs SiWx917 (Zephyr RTOS)"]
        WifiMgr["Wi-Fi Subsystem (NWP Co-Processor)"]
        GWVerify["Gateway Verifier (PSA Crypto / P-256)"]
        GWStream["Streamer & SHA-256 Digest"]
        BLECentral["BLE Central (128-bit UUIDs)"]
    end

    subgraph Target ["Target: ESP32 DevKit V1 (ESP-IDF)"]
        BLEPeripheral["BLE Peripheral (GATT Server)"]
        AuthModule["Target Auth & Nonce Challenge"]
        TargetVerify["Target Verifier (Mbed TLS / P-256)"]
        DualBankOTA["Dual-Bank OTA (ota_0 / ota_1)"]
        RollbackMgr["Rollback & Health Diagnostics"]
    end

    Server -->|HTTP / TLS Streaming| WifiMgr
    WifiMgr --> GWVerify
    GWVerify --> GWStream
    GWStream --> BLECentral
    BLECentral <-->|128-bit Custom UUIDs & Flow Control| BLEPeripheral
    BLEPeripheral --> AuthModule
    AuthModule --> TargetVerify
    TargetVerify --> DualBankOTA
    DualBankOTA --> RollbackMgr
```

---

## 2. Key Security Features in V2.0

1. **Independent Target-Side Firmware Authenticity:** The ESP32 does not rely on the gateway. The target independently authenticates the firmware image using ECDSA P-256 over canonical metadata and Mbed TLS before committing the partition to boot.
2. **128-bit Collision-Resistant BLE UUIDs:** Migrated away from deprecated 16-bit UUIDs (`0xFE00`) to RFC 4122 compliant 128-bit base UUID `5c34xxxx-8d2b-4d92-99e2-9b2f3d6411a0`.
3. **Automated Bootloader Rollback & Health Check:** Enabled `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`. The ESP32 runs automated self-diagnostics upon booting new images; if diagnostics fail or crash occurs, the 2nd stage bootloader reverts automatically to the operational partition.
4. **Hardware/Persistent Anti-Rollback:** Monotonic anti-rollback counters stored persistently in NVS prevent downgrade attacks.
5. **Mutual Device Authentication:** Eliminates blind trust in advertised BLE names via a cryptographic challenge-response protocol.
6. **Robust Flow Control:** Chunk sequence validation, duplicate chunk rejection, windowed acknowledgments, and buffer overflow prevention.
7. **Structured Observability:** Real-time throughput metrics, monotonic timestamps, SHA-256 digest logging, and post-boot verification tracking.
