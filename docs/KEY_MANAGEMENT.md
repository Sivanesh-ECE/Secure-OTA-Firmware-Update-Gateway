# Key Management & Provisioning Guide V2.0

## 1. Key Hierarchy

```mermaid
graph TD
    CA["Root Release Authority (Air-gapped)"] --> PrivKey["release_privkey.pem (ECDSA P-256)"]
    PrivKey --> Sig["Digital Signature over Canonical Release"]
    
    PubKey["release_pubkey.pem (SEC1 Point)"]
    PubKey --> GWKey["Gateway Trust Anchor (ec_public_key.h)"]
    PubKey --> TargetKey["Target Trust Anchor (target_ec_public_key.h)"]
    
    DevRoot["Device Root Secret (32B K_dev)"] --> GWShared["Gateway Challenge Verifier"]
    DevRoot --> TargetShared["Target HMAC Generator"]
```

## 2. Release Key Generation Procedure
To generate a new release signing key pair and export C trust headers:
```bash
python generate_keys_and_manifest.py --app-ver 2 --sec-ver 2
```
This automatically updates `ec_public_key.h` and `target_ec_public_key.h`.

## 3. Trust Anchor Provisioning
- **Gateway:** Compiled into `ec_public_key.h` in internal flash.
- **ESP32 Target:** Compiled into `target_ec_public_key.h` in internal flash (and bound with Secure Boot V2 if enabled).
- **Private Key Storage:** Never present on device; retained on secure signing build server.
