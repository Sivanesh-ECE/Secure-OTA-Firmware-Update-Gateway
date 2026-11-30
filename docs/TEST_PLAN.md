# Test Plan & Verification Matrix V2.0

## 1. Test Matrix Overview

| Test ID | Level | Test Description | Expected Result | Pass/Fail Criteria |
| :--- | :--- | :--- | :--- | :--- |
| **TC-CRYPTO-01** | Host Unit | Valid release signature verification | Verification passes | Return 0 |
| **TC-CRYPTO-02** | Host Unit | Tampered canonical bytes verification | Signature rejected | Raise exception |
| **TC-CRYPTO-03** | Host Unit | Corrupted signature bytes | Signature rejected | Raise exception |
| **TC-CRYPTO-04** | Host Unit | Untrusted public key verification | Verification fails | Raise exception |
| **TC-CRYPTO-05** | Host Unit | Anti-rollback counter check ($V_{sec} < V_{active}$) | Update rejected | Assert True |
| **TC-CRYPTO-06** | Host Unit | Target hardware ID mismatch | Update rejected | Assert True |
| **TC-PROTO-01** | Host Unit | Monotonic chunk sequence (0..N) | All chunks accepted | Status 0x00 |
| **TC-PROTO-02** | Host Unit | Missing chunk packet (e.g. 0 then 2) | Error returned | Status 0x06 |
| **TC-PROTO-03** | Host Unit | Duplicate chunk packet | Error returned | Status 0x06 |
| **TC-PROTO-04** | Host Unit | Oversized chunk payload (> 238 B) | Error returned | Status 0x02 |
| **TC-PROTO-05** | Host Unit | Premature finish call | Error returned | Status 0x02 |
| **TC-BUILD-01** | Toolchain | ESP32 Target build (`idf.py`) | Binary generated | Clean exit 0 |
| **TC-BUILD-02** | Toolchain | Gateway build (`west build`) | Binary generated | Clean exit 0 |
| **TC-HW-DEMO-A** | Hardware | Scenario A: Authorized target valid release | Update boots & confirms | Status 0x20 |
| **TC-HW-DEMO-B** | Hardware | Scenario B: Modified image binary | Final hash mismatch | Status 0x05 |
| **TC-HW-DEMO-C** | Hardware | Scenario C: Untrusted signature | Start command rejected | Status 0x09 |
| **TC-HW-DEMO-D** | Hardware | Scenario D: Spoofed target name | Challenge rejected | Disconnect |
| **TC-HW-DEMO-E** | Hardware | Scenario E: Older release downgrade | Rollback rejected | Status 0x03 |
| **TC-HW-DEMO-F** | Hardware | Scenario F: Interrupted transfer | Working slot preserved | Boot stable |
| **TC-HW-DEMO-G** | Hardware | Scenario G: Crashing test build | Automated rollback | Revert slot |
