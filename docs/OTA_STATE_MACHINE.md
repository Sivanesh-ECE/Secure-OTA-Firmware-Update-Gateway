# OTA State Machine Specification V2.0

```mermaid
stateDiagram-v2
    [*] --> IDLE
    
    IDLE --> CHALLENGE_EXCHANGE: Gateway Connects
    CHALLENGE_EXCHANGE --> SESSION_START_VALIDATION: Challenge Verified
    CHALLENGE_EXCHANGE --> IDLE: Auth Failed (Disconnect)
    
    SESSION_START_VALIDATION --> PARTITION_PREPARATION: Signature & SecVer Valid
    SESSION_START_VALIDATION --> REJECTED: Invalid Signature / Rollback Blocked
    
    PARTITION_PREPARATION --> CHUNK_TRANSFER_STREAMING: Inactive Partition Erased
    
    state CHUNK_TRANSFER_STREAMING {
        [*] --> RECEIVE_CHUNK
        RECEIVE_CHUNK --> VERIFY_SEQ
        VERIFY_SEQ --> WRITE_FLASH: Seq OK
        VERIFY_SEQ --> ABORT: Seq Error
        WRITE_FLASH --> UPDATE_HASH
        UPDATE_HASH --> SEND_ACK: Window / End
        SEND_ACK --> RECEIVE_CHUNK
    }
    
    CHUNK_TRANSFER_STREAMING --> INTEGRITY_FINALIZATION: All Chunks Received
    CHUNK_TRANSFER_STREAMING --> ABORT: Timeout / Error
    
    INTEGRITY_FINALIZATION --> BOOT_STAGING: Final SHA-256 Digest Matches
    INTEGRITY_FINALIZATION --> REJECTED: Digest Mismatch
    
    BOOT_STAGING --> REBOOTING: Boot Partition Set to Inactive Slot
    REBOOTING --> BOOT_HEALTH_CHECK: Target Boots New Partition
    
    BOOT_HEALTH_CHECK --> CONFIRMED_STABLE: Diagnostics Pass (cancel_rollback)
    BOOT_HEALTH_CHECK --> AUTOMATIC_ROLLBACK: Diagnostics Fail / Panic
    
    CONFIRMED_STABLE --> [*]
    AUTOMATIC_ROLLBACK --> [*]
    REJECTED --> IDLE
    ABORT --> IDLE
```

## State Explanations
1. **CHALLENGE_EXCHANGE:** Gateway sends random nonce; ESP32 responds with HMAC tag; binds session.
2. **SESSION_START_VALIDATION:** ESP32 independently verifies the ECDSA P-256 digital signature over canonical metadata using its embedded public key.
3. **PARTITION_PREPARATION:** Boot partition query selects inactive slot; `esp_ota_begin()` erases target partition.
4. **CHUNK_TRANSFER_STREAMING:** Sequential packet processing with Mbed TLS streaming hash.
5. **INTEGRITY_FINALIZATION:** End of stream validates computed hash against signed manifest hash.
6. **BOOT_HEALTH_CHECK:** Image boots with `ESP_OTA_IMG_PENDING_VERIFY`. Only if self-diagnostics pass is `esp_ota_mark_app_valid_cancel_rollback()` invoked.
