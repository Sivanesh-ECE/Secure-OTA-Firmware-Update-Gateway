# BLE OTA Protocol Specification V2.0

## 1. Service and Characteristics (128-bit UUIDs)

| Attribute | UUID (128-bit) | Properties | Description |
| :--- | :--- | :--- | :--- |
| **OTA Service** | `5c340001-8d2b-4d92-99e2-9b2f3d6411a0` | Primary | Top-level OTA service container |
| **Control Char** | `5c340002-8d2b-4d92-99e2-9b2f3d6411a0` | Write (Rsp/NoRsp) | Session management (`START`, `FINISH`, `ABORT`) |
| **Data Char** | `5c340003-8d2b-4d92-99e2-9b2f3d6411a0` | Write Without Response | High-throughput binary chunk streaming |
| **Status Char** | `5c340004-8d2b-4d92-99e2-9b2f3d6411a0` | Read, Notify | Progress acknowledgments and error status |
| **Auth Char** | `5c340005-8d2b-4d92-99e2-9b2f3d6411a0` | Read, Write, Indicate | Mutual device challenge-response handshake |

## 2. Command Packets

### `OTA_CMD_START_SESSION` (0x01)
```
[0x00]      cmd (0x01)
[0x01]      protocol_version (0x02)
[0x02..0x05] image_size (uint32_t, little-endian)
[0x06..0x09] app_version (uint32_t, little-endian)
[0x0A..0x0D] security_version (uint32_t, little-endian)
[0x0E..0x2D] expected_sha256 (32 bytes)
[0x2E..0x3D] target_id (16 bytes, ASCII null-terminated)
[0x3E..0x7D] ecdsa_signature (64 bytes raw r + s)
```

### `OTA_DATA_CHUNK`
```
[0x00..0x03] seq_num (uint32_t, little-endian)
[0x04..0x05] data_len (uint16_t, little-endian, <= 238)
[0x06..0xF3] payload (data_len bytes)
```

### `OTA_STATUS_RESP`
```
[0x00]      status (0x00 = OK, error codes)
[0x01..0x04] received_bytes (uint32_t, little-endian)
[0x05..0x08] next_expected_seq (uint32_t, little-endian)
[0x09]      flags (Bit 0: rollback enabled)
```
