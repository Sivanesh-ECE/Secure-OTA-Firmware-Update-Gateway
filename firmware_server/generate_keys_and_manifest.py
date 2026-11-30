#!/usr/bin/env python3
"""
Secure OTA Release Packager & Signer V2.0
Generates ECDSA P-256 digital signatures over deterministic canonical release payloads.
Generates C trust anchor header files for both Gateway and Target.
"""
import os
import sys
import json
import hashlib
import argparse
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature, encode_dss_signature
from cryptography.hazmat.backends import default_backend

SERVER_DIR = os.path.dirname(os.path.abspath(__file__))
FIRMWARE_DIR = os.path.join(SERVER_DIR, "firmware")
KEYS_DIR = os.path.join(SERVER_DIR, "keys")

PRIV_KEY_PATH = os.path.join(KEYS_DIR, "release_privkey.pem")
PUB_KEY_PATH = os.path.join(KEYS_DIR, "release_pubkey.pem")

HEADER_GATEWAY_KEY = os.path.join(SERVER_DIR, "ec_public_key.h")
HEADER_TARGET_KEY = os.path.join(SERVER_DIR, "target_ec_public_key.h")

def ensure_release_keys():
    os.makedirs(KEYS_DIR, exist_ok=True)
    if not os.path.exists(PRIV_KEY_PATH):
        print("[KeyGen] Generating new Release Signing ECDSA P-256 key pair...")
        private_key = ec.generate_private_key(ec.SECP256R1(), default_backend())
        public_key = private_key.public_key()

        with open(PRIV_KEY_PATH, "wb") as f:
            f.write(private_key.private_bytes(
                encoding=serialization.Encoding.PEM,
                format=serialization.PrivateFormat.PKCS8,
                encryption_algorithm=serialization.NoEncryption()
            ))

        with open(PUB_KEY_PATH, "wb") as f:
            f.write(public_key.public_bytes(
                encoding=serialization.Encoding.PEM,
                format=serialization.PublicFormat.SubjectPublicKeyInfo
            ))
        print(f"[KeyGen] Generated private key: {PRIV_KEY_PATH}")
        print(f"[KeyGen] Generated public key: {PUB_KEY_PATH}")
    else:
        print(f"[KeyGen] Loading existing private key: {PRIV_KEY_PATH}")
        with open(PRIV_KEY_PATH, "rb") as f:
            private_key = serialization.load_pem_private_key(f.read(), password=None, backend=default_backend())
        with open(PUB_KEY_PATH, "rb") as f:
            public_key = serialization.load_pem_public_key(f.read(), backend=default_backend())

    raw_pub = public_key.public_bytes(
        encoding=serialization.Encoding.X962,
        format=serialization.PublicFormat.UncompressedPoint
    )

    pub_pem_bytes = public_key.public_bytes(
        encoding=serialization.Encoding.PEM,
        format=serialization.PublicFormat.SubjectPublicKeyInfo
    )

    # 1. Export Gateway Trust Anchor (ec_public_key.h)
    raw_hex_array = ", ".join([f"0x{b:02x}" for b in raw_pub])
    gw_header = f"""/* Auto-generated Release Public Key Trust Anchor for Gateway V2.0 */
#ifndef EC_PUBLIC_KEY_H
#define EC_PUBLIC_KEY_H

#include <stdint.h>

#define RELEASE_KEY_ID "REL-SEC256R1-2026-V2"

static const uint8_t GATEWAY_EC_PUBLIC_KEY_RAW[65] = {{
    {raw_hex_array}
}};

#endif /* EC_PUBLIC_KEY_H */
"""
    with open(HEADER_GATEWAY_KEY, "w") as f:
        f.write(gw_header)

    # 2. Export Target Trust Anchor (target_ec_public_key.h)
    target_header = f"""/* Auto-generated Release Public Key Trust Anchor for ESP32 Target V2.0 */
#ifndef TARGET_EC_PUBLIC_KEY_H
#define TARGET_EC_PUBLIC_KEY_H

#include <stdint.h>

#define TARGET_TRUSTED_KEY_ID "REL-SEC256R1-2026-V2"

/* SEC1 65-byte uncompressed public key: 0x04 || X (32B) || Y (32B) */
static const uint8_t TARGET_EC_PUBLIC_KEY_RAW[65] = {{
    {raw_hex_array}
}};

#endif /* TARGET_EC_PUBLIC_KEY_H */
"""
    with open(HEADER_TARGET_KEY, "w") as f:
        f.write(target_header)

    return private_key, public_key, raw_pub

def compute_canonical_string(target_id, app_ver, sec_ver, img_size, sha256_hex, key_id):
    """
    Deterministic canonical payload string for V2.0:
    OTA_V2:<target_id>:<app_ver>:<sec_ver>:<img_size>:<sha256_hex>:<key_id>
    """
    return f"OTA_V2:{target_id}:{app_ver}:{sec_ver}:{img_size}:{sha256_hex}:{key_id}"

def build_and_sign_release(bin_path, app_ver=2, sec_ver=2, target_id="ESP32_DEVKIT_V1", release_notes=""):
    os.makedirs(FIRMWARE_DIR, exist_ok=True)
    if not os.path.exists(bin_path):
        raise FileNotFoundError(f"Firmware binary not found: {bin_path}")

    private_key, public_key, raw_pub = ensure_release_keys()
    key_id = "REL-SEC256R1-2026-V2"

    with open(bin_path, "rb") as f:
        bin_data = f.read()

    img_size = len(bin_data)
    if img_size == 0 or img_size > 0x100000: # 1 MB maximum for OTA partition
        raise ValueError(f"Invalid image size {img_size} bytes (partition limit is 1MB)")

    sha256_hex = hashlib.sha256(bin_data).hexdigest()
    canonical_str = compute_canonical_string(target_id, app_ver, sec_ver, img_size, sha256_hex, key_id)
    canonical_bytes = canonical_str.encode('utf-8')

    # Digital signature using ECDSA P-256 + SHA-256
    der_signature = private_key.sign(canonical_bytes, ec.ECDSA(hashes.SHA256()))

    r, s = decode_dss_signature(der_signature)
    raw_signature = r.to_bytes(32, byteorder='big') + s.to_bytes(32, byteorder='big')

    manifest = {
        "schema_version": "2.0",
        "target_id": target_id,
        "app_version": app_ver,
        "app_version_str": f"{app_ver}.0.0",
        "security_version": sec_ver,
        "image_size": img_size,
        "image_sha256": sha256_hex,
        "key_id": key_id,
        "download_url": f"/firmware/{os.path.basename(bin_path)}",
        "canonical_str": canonical_str,
        "signature_der_hex": der_signature.hex(),
        "signature_raw_hex": raw_signature.hex(),
        "release_notes": release_notes
    }

    manifest_path = os.path.join(FIRMWARE_DIR, "manifest.json")
    with open(manifest_path, "w") as f:
        json.dump(manifest, f, indent=4)

    sig_bin_path = os.path.join(FIRMWARE_DIR, "manifest.sig")
    with open(sig_bin_path, "wb") as f:
        f.write(der_signature)

    # Verification test
    public_key.verify(der_signature, canonical_bytes, ec.ECDSA(hashes.SHA256()))
    print(f"[Release V2] Successfully created and signed release v{app_ver}.0.0 (sec {sec_ver})")
    print(f"[Release V2] Size: {img_size} bytes, SHA-256: {sha256_hex}")
    print(f"[Release V2] Canonical String: {canonical_str}")
    return manifest

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Secure OTA Release Generator V2.0")
    parser.add_argument("--bin", default=os.path.join(FIRMWARE_DIR, "esp32_app.bin"), help="Path to firmware binary")
    parser.add_argument("--app-ver", type=int, default=2, help="Application version integer")
    parser.add_argument("--sec-ver", type=int, default=2, help="Anti-rollback security version integer")
    parser.add_argument("--target", default="ESP32_DEVKIT_V1", help="Target hardware ID")
    parser.add_argument("--notes", default="Release v2.0 production candidate", help="Release notes")
    args = parser.parse_args()

    build_and_sign_release(args.bin, args.app_ver, args.sec_ver, args.target, args.notes)
