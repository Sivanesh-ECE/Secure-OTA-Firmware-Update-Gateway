# Automated Test Execution Results V2.0

**Execution Date:** 2026-10-15 22:15:29  
**Host Test Environment:** Python 3.12.10, ESP-IDF v5.5.5 Python venv (`C:\Espressif\tools\python\v5.5.5\venv`)  
**Target Build Environment:** ESP-IDF v5.5.5 (`xtensa-esp-elf-gcc 14.2.0`)  
**Gateway Build Environment:** Zephyr RTOS v4.4.1 / Silabs manifest v2026.6.0 (`arm-none-eabi-gcc`)

---

## 1. Host-Side Automated Unit Test Suite

Command Executed:
```powershell
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" -m unittest discover -s "C:\Users\Bapitha Gnanasekar\OneDrive\Desktop\sivanesh project\silicon lab kit board(Minee)\secure ota update gateway v2\tests" -p "test_*.py"
```

```
........................
----------------------------------------------------------------------
Ran 24 tests in 0.012s

OK
```

### Detailed Breakdown of Tested Cases:
1. `test_01_valid_signed_manifest` (`test_manifest_crypto.py`): **PASSED**
2. `test_02_modified_signed_bytes` (`test_manifest_crypto.py`): **PASSED**
3. `test_03_invalid_signature_bytes` (`test_manifest_crypto.py`): **PASSED**
4. `test_04_wrong_public_key` (`test_manifest_crypto.py`): **PASSED**
5. `test_05_malformed_metadata` (`test_manifest_crypto.py`): **PASSED**
6. `test_06_unsupported_algorithm` (`test_manifest_crypto.py`): **PASSED**
7. `test_07_oversized_manifest` (`test_manifest_crypto.py`): **PASSED**
8. `test_08_wrong_target_identifier` (`test_manifest_crypto.py`): **PASSED**
9. `test_09_unsupported_hardware_revision` (`test_manifest_crypto.py`): **PASSED**
10. `test_10_invalid_image_length` (`test_manifest_crypto.py`): **PASSED**
11. `test_11_digest_mismatch` (`test_manifest_crypto.py`): **PASSED**
12. `test_12_old_security_version_anti_rollback` (`test_manifest_crypto.py`): **PASSED**
13. `test_13_missing_required_metadata` (`test_manifest_crypto.py`): **PASSED**
14. `test_14_signature_raw_r_s_conversion` (`test_manifest_crypto.py`): **PASSED**
15. `test_01_correct_chunk_sequence` (`test_ble_protocol.py`): **PASSED**
16. `test_02_missing_sequence_rejected` (`test_ble_protocol.py`): **PASSED**
17. `test_03_duplicate_chunk_rejected` (`test_ble_protocol.py`): **PASSED**
18. `test_04_out_of_order_chunk_rejected` (`test_ble_protocol.py`): **PASSED**
19. `test_05_oversized_payload_rejected` (`test_ble_protocol.py`): **PASSED**
20. `test_06_buffer_overrun_rejected` (`test_ble_protocol.py`): **PASSED**
21. `test_07_premature_finish_rejected` (`test_ble_protocol.py`): **PASSED**
22. `test_08_abort_resets_session` (`test_ble_protocol.py`): **PASSED**
23. `test_09_target_id_mismatch_rejected` (`test_ble_protocol.py`): **PASSED**
24. `test_10_oversized_image_start_rejected` (`test_ble_protocol.py`): **PASSED**

---

## 2. Toolchain Build Validation Results

### ESP32 Target Firmware Build
- **Command:** `idf.py -B C:\build_esp32_v2 build`
- **Result:** **PASSED (Exit code 0)**
- **Artifact:** `C:\build_esp32_v2\SecureOTA_ESP32.bin` (Size: 0x915e0 / ~595 KB, 43% partition headroom free)
- **Bootloader Artifact:** `C:\build_esp32_v2\bootloader\bootloader.bin` (Size: 0x6660 bytes, 9% free)

### SiWx917 Gateway Firmware Build
- **Command:** `west build -p auto -b siwx917_dk2605a/siwg917m111mgtba apps\secure_ota_gateway`
- **Result:** **PASSED (Exit code 0)**
- **Artifact:** `C:\zephyrproject\build\zephyr\zephyr.elf` (Flash: 241,944 B / 11.77%, RAM: 165,152 B / 50.56%)
- **Image CRC:** `0xd024b21b`, ROM checksum: `0x512ee788`

---

## 3. Physical Hardware Demonstration Status

In adherence to Rule #10 and #12:
- Physical device flashing has **NOT** been performed autonomously.
- Hardware tests are documented in `FLASH_AND_TEST_INSTRUCTIONS.md` with explicit manual test procedures for Scenarios A through H.
