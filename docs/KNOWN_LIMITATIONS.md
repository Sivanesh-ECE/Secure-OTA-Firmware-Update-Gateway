# Known Limitations & Residual Risk Analysis V2.0

## 1. Hardware-Specific Limitations
1. **eFuse Anti-Rollback vs NVS Counter:**
   - In development mode, the anti-rollback counter is stored in persistent NVS (`ota_sec` namespace).
   - If an attacker gains full physical flash access with a programmer, they could erase NVS to attempt a rollback.
   - *Production path:* Program hardware eFuse security bits using `CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK=y` (irreversible, requires permanent hardware fuse burning).
2. **Pre-Shared Device Root Key:**
   - Mutual device authentication currently uses a configured default pre-shared key for prototype demonstration.
   - *Production path:* Provision unique per-device symmetric keys or ECC device certificates into secure hardware elements (e.g. ATECC608 or internal eFuse block).

## 2. Network & Transport Limitations
1. **Local HTTP Server Transport:**
   - The testbed laptop firmware release server uses HTTP port 8080.
   - Transport encryption is compensated by full end-to-end ECDSA P-256 digital signature verification on the gateway and target.
   - *Production path:* Transition to HTTPS with Root CA x509 validation once a public DNS domain and server certificates are provisioned.

## 3. BLE Throughput
- Wire chunk payload is bounded to 238 bytes based on negotiated ATT MTU 247.
- Average throughput is ~15-25 KB/s over 1M PHY BLE, taking ~25-35 seconds to stream a 600 KB image.
