# V2.0 Security Architecture & Design Document

## 1. Principles of Operation
- **Zero Trust Gateway:** The gateway is treated as an untrusted forwarder. Even if an attacker gains root code execution on the SiWx917 gateway, they cannot compel the ESP32 to boot arbitrary code because the private release signing key is never stored on the gateway.
- **End-to-End Cryptography:** Firmware images and manifests are signed at release time with ECDSA P-256 (SECP256R1) using SHA-256 digests.
- **Deterministic Canonicalization:** The signed bytes follow a strict, non-ambiguous canonical format:
  `OTA_V2:<target_id>:<app_version>:<security_version>:<image_size>:<sha256_hex>:<key_id>`

## 2. Key Management & Rotation
- **Release Signing Key (`release_privkey.pem`):** Stored strictly on the offline signing machine.
- **Gateway Trust Anchor (`ec_public_key.h`):** 65-byte uncompressed public key point compiled into Zephyr read-only memory.
- **Target Trust Anchor (`target_ec_public_key.h`):** 65-byte uncompressed public key point compiled into ESP32 read-only text memory.

## 3. Mutual Authentication Handshake
1. Gateway generates a cryptographically fresh 16-byte nonce $N_g$ using `psa_generate_random()`.
2. Gateway transmits $N_g$ to the ESP32 Auth characteristic (`5c340005-8d2b-4d92-99e2-9b2f3d6411a0`).
3. ESP32 computes $\text{HMAC-SHA256}(N_g, K_{dev})$ and returns its target ID, security version, and auth tag.
4. Gateway confirms valid target identity before proceeding to send the signed start command.
