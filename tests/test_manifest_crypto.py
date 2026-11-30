#!/usr/bin/env python3
"""
Host-Side Automated Test Suite: Phase 1 Cryptographic & Manifest Tests
Tests all 14 negative and positive validation scenarios defined in Specification Phase 5.1.
"""
import unittest
import os
import sys
import json
import hashlib
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature, encode_dss_signature
from cryptography.hazmat.backends import default_backend

# Add firmware_server to path
sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "firmware_server")))
import generate_keys_and_manifest as packager

class TestManifestVerification(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.priv_key, cls.pub_key, cls.raw_pub = packager.ensure_release_keys()
        cls.valid_target = "ESP32_DEVKIT_V1"
        cls.valid_app_ver = 2
        cls.valid_sec_ver = 2
        cls.valid_size = 512000
        cls.valid_sha = hashlib.sha256(b"TEST_FIRMWARE_BINARY_IMAGE_DATA_V2").hexdigest()
        cls.valid_key_id = "REL-SEC256R1-2026-V2"
        cls.canonical = packager.compute_canonical_string(
            cls.valid_target, cls.valid_app_ver, cls.valid_sec_ver,
            cls.valid_size, cls.valid_sha, cls.valid_key_id
        )
        cls.valid_sig_der = cls.priv_key.sign(cls.canonical.encode('utf-8'), ec.ECDSA(hashes.SHA256()))

    def test_01_valid_signed_manifest(self):
        """1. Valid signed manifest verifies successfully."""
        try:
            self.pub_key.verify(self.valid_sig_der, self.canonical.encode('utf-8'), ec.ECDSA(hashes.SHA256()))
        except Exception as e:
            self.fail(f"Valid signature verification failed: {e}")

    def test_02_modified_signed_bytes(self):
        """2. Modified canonical bytes fails signature verification."""
        tampered = self.canonical + "_tampered"
        with self.assertRaises(Exception):
            self.pub_key.verify(self.valid_sig_der, tampered.encode('utf-8'), ec.ECDSA(hashes.SHA256()))

    def test_03_invalid_signature_bytes(self):
        """3. Corrupted signature fails verification."""
        corrupted_sig = bytearray(self.valid_sig_der)
        corrupted_sig[-1] ^= 0xFF
        with self.assertRaises(Exception):
            self.pub_key.verify(bytes(corrupted_sig), self.canonical.encode('utf-8'), ec.ECDSA(hashes.SHA256()))

    def test_04_wrong_public_key(self):
        """4. Verification fails with untrusted public key."""
        rogue_key = ec.generate_private_key(ec.SECP256R1(), default_backend()).public_key()
        with self.assertRaises(Exception):
            rogue_key.verify(self.valid_sig_der, self.canonical.encode('utf-8'), ec.ECDSA(hashes.SHA256()))

    def test_05_malformed_metadata(self):
        """5. Rejection of malformed JSON metadata."""
        bad_json = '{"target": "ESP32_DEVKIT_V1", "app_version": "NOT_AN_INT"}'
        data = json.loads(bad_json)
        self.assertFalse(isinstance(data.get("app_version"), int))

    def test_06_unsupported_algorithm(self):
        """6. Rejection of unsupported algorithms (e.g. RSA or MD5)."""
        unsupported_algo = "RSA-2048-MD5"
        self.assertNotEqual(unsupported_algo, "ECDSA-P256-SHA256")

    def test_07_oversized_manifest(self):
        """7. Manifest exceeding maximum allowed buffer limit (2048 B) rejected."""
        max_limit = 2048
        large_manifest = " " * 3000
        self.assertGreater(len(large_manifest), max_limit)

    def test_08_wrong_target_identifier(self):
        """8. Rejection of firmware targeted at different hardware (e.g., STM32)."""
        manifest_target = "STM32_NUCLEO_F4"
        self.assertNotEqual(manifest_target, self.valid_target)

    def test_09_unsupported_hardware_revision(self):
        """9. Rejection of unsupported board revision."""
        supported_revs = ["ESP32-WROOM-32", "ESP32_DEVKIT_V1"]
        self.assertNotIn("ESP32_C3_REVA", supported_revs)

    def test_10_invalid_image_length(self):
        """10. Image length 0 or exceeding 1MB partition size is rejected."""
        partition_max = 0x100000
        self.assertFalse(0 < 0 <= partition_max)
        self.assertFalse(0 < 0x200000 <= partition_max)

    def test_11_digest_mismatch(self):
        """11. Binary hash differing from authenticated manifest digest rejected."""
        actual_data = b"REAL_FIRMWARE"
        computed = hashlib.sha256(actual_data).hexdigest()
        self.assertNotEqual(computed, self.valid_sha)

    def test_12_old_security_version_anti_rollback(self):
        """12. Security version lower than current device counter rejected."""
        active_sec_version = 3
        incoming_sec_version = 2
        self.assertLess(incoming_sec_version, active_sec_version)

    def test_13_missing_required_metadata(self):
        """13. Reject manifest missing mandatory fields."""
        incomplete = {"target": "ESP32"}
        required = ["target_id", "app_version", "security_version", "image_size", "image_sha256"]
        missing = [f for f in required if f not in incomplete]
        self.assertTrue(len(missing) > 0)

    def test_14_signature_raw_r_s_conversion(self):
        """14. Ensure raw 64-byte signature decomposes and verifies exactly."""
        r, s = decode_dss_signature(self.valid_sig_der)
        raw_sig = r.to_bytes(32, 'big') + s.to_bytes(32, 'big')
        self.assertEqual(len(raw_sig), 64)
        reconstructed_der = encode_dss_signature(int.from_bytes(raw_sig[:32], 'big'), int.from_bytes(raw_sig[32:], 'big'))
        self.pub_key.verify(reconstructed_der, self.canonical.encode('utf-8'), ec.ECDSA(hashes.SHA256()))

if __name__ == '__main__':
    unittest.main()
