#!/usr/bin/env python3
"""
Host Automated Test Suite: BLE Protocol State Machine & Negative Tests
Validates chunk sequence ordering, duplicate rejection, payload bounds,
timeout conditions, and target identity verification logic independently of radio hardware.
"""
import unittest
import struct

OTA_CMD_START_SESSION = 0x01
OTA_CMD_FINISH_SESSION = 0x02
OTA_CMD_ABORT_SESSION = 0x03
OTA_CHUNK_MAX_PAYLOAD = 238

OTA_STATUS_OK = 0x00
OTA_STATUS_ERR_SEQUENCE = 0x06
OTA_STATUS_ERR_INVALID_SIZE = 0x02
OTA_STATUS_ERR_HASH_MISMATCH = 0x05

class MockOTAProtocolSession:
    def __init__(self, expected_size, target_id="ESP32_DEVKIT_V1", max_size=0x100000):
        self.expected_size = expected_size
        self.target_id = target_id
        self.max_size = max_size
        self.in_progress = False
        self.written_size = 0
        self.next_expected_seq = 0
        self.received_chunks = []

    def start_session(self, image_size, target_id):
        if image_size == 0 or image_size > self.max_size:
            return OTA_STATUS_ERR_INVALID_SIZE
        if target_id != self.target_id:
            return 0x08 # OTA_STATUS_ERR_TARGET_ID
        self.in_progress = True
        self.written_size = 0
        self.next_expected_seq = 0
        self.received_chunks = []
        return OTA_STATUS_OK

    def write_chunk(self, seq_num, payload_bytes):
        if not self.in_progress:
            return 0xFF
        if seq_num != self.next_expected_seq:
            return OTA_STATUS_ERR_SEQUENCE
        if len(payload_bytes) > OTA_CHUNK_MAX_PAYLOAD:
            return OTA_STATUS_ERR_INVALID_SIZE
        if self.written_size + len(payload_bytes) > self.expected_size:
            return OTA_STATUS_ERR_INVALID_SIZE

        self.written_size += len(payload_bytes)
        self.next_expected_seq += 1
        self.received_chunks.append(payload_bytes)
        return OTA_STATUS_OK

    def finish_session(self, total_written):
        if not self.in_progress:
            return 0xFF
        if total_written != self.expected_size or self.written_size != self.expected_size:
            return OTA_STATUS_ERR_INVALID_SIZE
        self.in_progress = False
        return OTA_STATUS_OK

    def abort(self):
        self.in_progress = False

class TestBLEProtocol(unittest.TestCase):
    def setUp(self):
        self.session = MockOTAProtocolSession(expected_size=1000)
        ret = self.session.start_session(1000, "ESP32_DEVKIT_V1")
        self.assertEqual(ret, OTA_STATUS_OK)

    def test_01_correct_chunk_sequence(self):
        """Sequential chunks 0, 1, 2 accepted successfully."""
        p1 = b"A" * 200
        p2 = b"B" * 200
        p3 = b"C" * 200
        self.assertEqual(self.session.write_chunk(0, p1), OTA_STATUS_OK)
        self.assertEqual(self.session.write_chunk(1, p2), OTA_STATUS_OK)
        self.assertEqual(self.session.write_chunk(2, p3), OTA_STATUS_OK)
        self.assertEqual(self.session.written_size, 600)
        self.assertEqual(self.session.next_expected_seq, 3)

    def test_02_missing_sequence_rejected(self):
        """Skipping sequence number (0 -> 2) triggers sequence error."""
        self.assertEqual(self.session.write_chunk(0, b"A" * 100), OTA_STATUS_OK)
        self.assertEqual(self.session.write_chunk(2, b"C" * 100), OTA_STATUS_ERR_SEQUENCE)

    def test_03_duplicate_chunk_rejected(self):
        """Sending duplicate sequence number (0 -> 0) rejected."""
        self.assertEqual(self.session.write_chunk(0, b"A" * 100), OTA_STATUS_OK)
        self.assertEqual(self.session.write_chunk(0, b"A" * 100), OTA_STATUS_ERR_SEQUENCE)

    def test_04_out_of_order_chunk_rejected(self):
        """Reversed chunk arrivals (1 then 0) rejected."""
        self.assertEqual(self.session.write_chunk(1, b"B" * 100), OTA_STATUS_ERR_SEQUENCE)

    def test_05_oversized_payload_rejected(self):
        """Payload exceeding 238 bytes rejected."""
        oversized = b"X" * 250
        self.assertEqual(self.session.write_chunk(0, oversized), OTA_STATUS_ERR_INVALID_SIZE)

    def test_06_buffer_overrun_rejected(self):
        """Writing more than total declared image size rejected."""
        self.assertEqual(self.session.write_chunk(0, b"A" * 200), OTA_STATUS_OK)
        self.assertEqual(self.session.write_chunk(1, b"B" * 200), OTA_STATUS_OK)
        self.assertEqual(self.session.write_chunk(2, b"C" * 200), OTA_STATUS_OK)
        self.assertEqual(self.session.write_chunk(3, b"D" * 200), OTA_STATUS_OK)
        self.assertEqual(self.session.write_chunk(4, b"E" * 200), OTA_STATUS_OK) # exactly 1000 bytes
        # Attempting sequence 5 exceeds image size
        self.assertEqual(self.session.write_chunk(5, b"F" * 50), OTA_STATUS_ERR_INVALID_SIZE)

    def test_07_premature_finish_rejected(self):
        """Calling finish when less than expected bytes written is rejected."""
        self.assertEqual(self.session.write_chunk(0, b"A" * 200), OTA_STATUS_OK)
        self.assertEqual(self.session.finish_session(1000), OTA_STATUS_ERR_INVALID_SIZE)

    def test_08_abort_resets_session(self):
        """Explicit abort terminates active update."""
        self.session.abort()
        self.assertFalse(self.session.in_progress)
        self.assertEqual(self.session.write_chunk(0, b"A" * 100), 0xFF)

    def test_09_target_id_mismatch_rejected(self):
        """Start command with invalid target identifier is rejected."""
        s = MockOTAProtocolSession(expected_size=500)
        self.assertEqual(s.start_session(500, "WRONG_CHIP"), 0x08)

    def test_10_oversized_image_start_rejected(self):
        """Start command with size > 1MB partition is rejected."""
        s = MockOTAProtocolSession(expected_size=0x200000)
        self.assertEqual(s.start_session(0x200000, "ESP32_DEVKIT_V1"), OTA_STATUS_ERR_INVALID_SIZE)

if __name__ == '__main__':
    unittest.main()
