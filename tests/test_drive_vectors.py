#!/usr/bin/env python3
"""Verify drive and named-storage interoperability vectors against the generated mirrors."""

import argparse
import json
from pathlib import Path
import struct
import sys
import unittest
import zlib
from zlib import crc32


HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "src"))

import opendisplay_protocol as protocol
from opendisplay_structs import ConfigPacketType, FlashSlotState

VECTOR_FILE = HERE / "drive_vectors.json"
PANEL_ID = 0x001E
INSTANCE, BINDING, HEAD, MODE = 0, 0, 2, 1
FRAME_VALUES = (0x00, 0x55, 0xAA)
ERROR_LOW, ERROR_HIGH = 1, 2
ENCODED_FIELD = "zlib_level_6_window_bits_9"
PANEL = ConfigPacketType.OD_PKT_DISPLAY_PANEL
DRIVE_MODE = ConfigPacketType.OD_PKT_DISPLAY_MODE
LUT = ConfigPacketType.OD_PKT_DISPLAY_LUT
CALIBRATION = ConfigPacketType.OD_PKT_DISPLAY_CAL
VALID = FlashSlotState.OD_FLASH_SLOT_VALID
MEMBER = FlashSlotState.OD_FLASH_SLOT_MEMBER
BAD = FlashSlotState.OD_FLASH_SLOT_BAD
STORE_ONLY = protocol.DRIVE_WRITE_FLAG_STORE_ONLY
COMPRESSED = protocol.DRIVE_WRITE_FLAG_COMPRESSED
CARD_HEADER_SIZE = protocol.OD_ODF2_HEADER_SIZE
CARD_PATH = f"/OD/{HEAD:03}.ODF"


def command(opcode, *fields):
    return struct.pack(">H", opcode) + bytes(fields)


def reply(echo, *fields, status=protocol.RESP_ACK):
    return bytes((status, echo, *fields))


def nack(echo, *fields):
    return reply(echo, *fields, status=protocol.RESP_NACK)


def encode_zlib(data, window_bits=9, level=6):
    encoder = zlib.compressobj(level=level, wbits=window_bits)
    return encoder.compress(data) + encoder.flush()


def record(packet_type, body):
    return struct.pack("<BH", packet_type, len(body)) + body


def mode_records(packets):
    panel = next(body for kind, body in packets if kind == PANEL and body[0] == INSTANCE)
    mode = next(body for kind, body in packets if kind == DRIVE_MODE and body[:2] == bytes((INSTANCE, MODE)))
    lut_slots = mode[19:19 + mode[15]]
    luts_by_slot = {}
    for kind, body in packets:
        if kind == LUT and body[0] == INSTANCE:
            luts_by_slot.setdefault(body[1] & 0x7F, body)
    lut_records = [record(LUT, b"" if slot == 0xFF else luts_by_slot[slot]) for slot in lut_slots]
    return record(PANEL, panel) + record(DRIVE_MODE, mode) + b"".join(lut_records)


def fingerprint_input(identity, packets, binding=BINDING):
    return b"ODK1" + identity + struct.pack("<HB", PANEL_ID, binding) + mode_records(packets)


def fingerprint(identity, packets, binding=BINDING):
    return crc32(fingerprint_input(identity, packets, binding))


def with_crc(header):
    return header + struct.pack("<I", crc32(header))


class Fixture:
    def __init__(self, panel):
        self.panel_inputs = panel
        self.packets = [(row["id"], bytes.fromhex(row["body_hex"])) for row in panel["packets"]]
        mode = next(body for kind, body in self.packets
                    if kind == DRIVE_MODE and body[:2] == bytes((INSTANCE, MODE)))
        self.width, self.height = panel["width"], panel["height"]
        self.scheme, self.passes = mode[14:16]
        self.glass_low, self.glass_high = struct.unpack_from("<bb", mode, 16)
        self.sensor_low = self.glass_low + ERROR_HIGH
        self.sensor_high = self.glass_high - ERROR_LOW
        self.lut_slots = mode[19:19 + self.passes]
        code_map = sum(code << (2 * index) for index, code in enumerate(range(4)))
        self.identity = struct.pack("<HH4xB5xB", self.width, self.height, panel["color_scheme"], code_map)
        self.frame_size = ((self.width * 2 + 7) // 8) * self.height
        self.payload = b"".join(bytes((value,)) * self.frame_size for value in FRAME_VALUES)
        self.total = self.passes * self.frame_size
        self.digest = crc32(self.payload)
        self.key = fingerprint(self.identity, self.packets)
        self.compressed = encode_zlib(self.payload)

    def start(self, compressed):
        flags = STORE_ONLY | (COMPRESSED if compressed else 0)
        header = command(protocol.CMD_DRIVE_WRITE_START, MODE, 0, flags, HEAD, self.passes)
        size = struct.pack("<I", self.total) if compressed else b""
        return header + size + struct.pack("<I", self.digest)

    def detail(self, index, state, role, availability, digest, bounds):
        prefix = reply(protocol.RESP_FLASH_SLOT_DETAIL, index, state, role, HEAD,
                       MODE, self.passes, self.scheme, availability)
        return prefix + struct.pack("<IIbb", digest, self.key, *bounds)

    def raw_header(self, part):
        return with_crc(b"ODM1" + struct.pack(
            "<BBBBHHIIIBB2x", VALID, self.scheme, self.passes, part,
            self.width, self.height, self.frame_size, self.digest, self.key, HEAD, MODE,
        ))

    def card_header(self, reservation):
        magic, index, digest = ((protocol.OD_ODP2_MAGIC, HEAD, 0) if reservation
                                else (protocol.OD_ODF2_MAGIC, 0, self.digest))
        return with_crc(struct.pack("<I", magic) + self.identity + struct.pack(
            "<BIBBBxII", index, digest, MODE, self.passes, self.scheme, self.frame_size, self.key,
        ))

    def decode_start(self, packet, streaming=True):
        if len(packet) < 7 or packet[:2] != command(protocol.CMD_DRIVE_WRITE_START):
            raise ValueError("invalid START header")
        mode, refresh, flag, head, passes = packet[2:7]
        if refresh or flag not in (STORE_ONLY, STORE_ONLY | COMPRESSED):
            raise ValueError("invalid named START flags or refresh")
        compressed = bool(flag & COMPRESSED)
        if len(packet) != (15 if compressed else 11):
            raise ValueError("invalid named START size")
        if (head, mode, passes) != (HEAD, MODE, self.passes):
            raise ValueError("START conflicts with the arm or pass count")
        if compressed:
            declared, = struct.unpack_from("<I", packet, 7)
            if declared != self.total or not streaming:
                raise ValueError("compression unavailable or size mismatch")
        return compressed, struct.unpack_from("<I", packet, len(packet) - 4)[0]

    def decode_data(self, data, compressed):
        if compressed:
            if len(data) < 2:
                raise ValueError("short zlib header")
            header, flags = data[:2]
            if header & 0x0F != 8 or header >> 4 > 1 or flags & 0x20 or (256 * header + flags) % 31:
                raise ValueError("unsupported zlib header")
            stream = zlib.decompressobj(wbits=9)
            try:
                data = stream.decompress(data, self.total + 1)
            except zlib.error as error:
                raise ValueError("invalid zlib stream") from error
            if not stream.eof or stream.unused_data or stream.unconsumed_tail:
                raise ValueError("incomplete or trailing zlib data")
        if len(data) != self.total:
            raise ValueError("wrong uncompressed length")
        return data

    def finish(self, start, data):
        compressed, declared_digest = self.decode_start(start)
        echo = protocol.RESP_DIRECT_WRITE_REFRESH_SUCCESS
        if crc32(self.decode_data(data, compressed)) != declared_digest:
            echo = protocol.RESP_DIRECT_WRITE_REFRESH_TIMEOUT
        return reply(echo)

    def restart_offset(self, path, file):
        if path != CARD_PATH or len(file) != CARD_HEADER_SIZE + self.total:
            raise ValueError("wrong path or reservation length")
        body, checksum = file[:CARD_HEADER_SIZE - 4], file[CARD_HEADER_SIZE - 4:CARD_HEADER_SIZE]
        if crc32(body) != int.from_bytes(checksum, "little"):
            raise ValueError("reservation checksum mismatch")
        if body != self.card_header(reservation=True)[:-4]:
            raise ValueError("unrecognized or incompatible reservation")
        return CARD_HEADER_SIZE

    def check_ack(self, name, reply):
        if reply != self.exchange()[name]:
            raise ValueError("wrong named transfer reply")

    def exchange(self):
        arm = command(protocol.CMD_FLASH_PRELOAD, HEAD, MODE)
        bounds = self.sensor_low, self.sensor_high
        display = protocol.CMD_FLASH_DISPLAY
        detail = protocol.CMD_FLASH_SLOT_DETAIL
        records = struct.pack("<BBI", HEAD, VALID, self.digest)
        for index in range(HEAD + 1, HEAD + self.passes):
            records += struct.pack("<BBI", index, MEMBER, 0)
        return {
            "arm": arm,
            "arm_ack": reply(protocol.RESP_FLASH_PRELOAD, HEAD, MODE, self.passes),
            "config_read": command(protocol.CMD_CONFIG_READ),
            "config_read_reply_prefix": reply(protocol.RESP_CONFIG_READ),
            "start_compressed": self.start(compressed=True),
            "start_plain": self.start(compressed=False),
            "start_ack": reply(protocol.RESP_DRIVE_WRITE_START, MODE, self.passes, 0x7F),
            "data_prefix": command(protocol.CMD_DIRECT_WRITE_DATA),
            "data_ack": reply(protocol.RESP_DIRECT_WRITE_DATA_ACK),
            "end": command(protocol.CMD_DIRECT_WRITE_END, 0),
            "end_ack": reply(protocol.RESP_DIRECT_WRITE_END_ACK),
            "completed": reply(protocol.RESP_DIRECT_WRITE_REFRESH_SUCCESS),
            "commit_failed": reply(protocol.RESP_DIRECT_WRITE_REFRESH_TIMEOUT),
            "list_request": command(protocol.CMD_FLASH_LIST, HEAD),
            "list_tail_page": reply(protocol.RESP_FLASH_LIST, self.passes) + records,
            "head_detail_query": command(detail, HEAD),
            "head_detail": self.detail(HEAD, VALID, 1, 0, self.digest, bounds),
            "member_detail_query": command(detail, HEAD + 1),
            "member_detail": self.detail(HEAD + 1, MEMBER, 2, 0, self.digest, bounds),
            "queue_member": command(display, HEAD + 1),
            "queue_member_refusal": nack(protocol.RESP_FLASH_DISPLAY),
            "queue_head": command(display, HEAD),
            "queue_head_ack": reply(protocol.RESP_FLASH_DISPLAY, HEAD),
            "reservation_detail_query": command(detail, HEAD),
            "reservation_detail": self.detail(HEAD, BAD, 0, 7, 0, (0x7F, 0x7F)),
            "restart_arm": arm + b"\x01",
            "restart_arm_ack": reply(protocol.RESP_FLASH_PRELOAD, HEAD, MODE, self.passes, 1),
        }


def live_errors():
    start_errors = {
        "lut_resolution": protocol.OD_ERR_DRIVE_NO_CONFIG,
        "bad_inline_lut": protocol.OD_ERR_DRIVE_BAD_SIZE,
        "preflight_sequence_refusal": protocol.OD_ERR_DRIVE_SEQ_UNSUPPORTED,
        "pass_zero_bring_up_busy": protocol.OD_ERR_DRIVE_PANEL_BUSY,
        "execution_fault": protocol.OD_ERR_DRIVE_RUNTIME,
    }
    return {
        **{name: nack(protocol.RESP_DRIVE_WRITE_START, code, 4)
           for name, code in start_errors.items()},
        "data_execution_fault": nack(protocol.RESP_DIRECT_WRITE_DATA_ACK),
        "end_ack": reply(protocol.RESP_DIRECT_WRITE_END_ACK),
        "end_execution_fault": nack(protocol.RESP_DIRECT_WRITE_END_ACK),
        "end_refresh_timeout": reply(protocol.RESP_DIRECT_WRITE_REFRESH_TIMEOUT),
        "end_success": reply(protocol.RESP_DIRECT_WRITE_REFRESH_SUCCESS),
    }


def standalone_transactions():
    detail = protocol.RESP_FLASH_SLOT_DETAIL
    reinit = protocol.CMD_FLASH_REINITIALIZE
    reinit_echo = protocol.RESP_FLASH_REINITIALIZE
    token = bytes.fromhex("11 22 33 44 55 66 77 88")
    current_map = 0xE1
    stored_map = 0xE4
    return {
        "identification_pending": {
            "assumption": (
                "The configured display candidate (0xB4) requires identification. At least one "
                "qualified set for M=1 passes the destination and resource checks."
            ),
            **encode_hex({
                "request": command(protocol.CMD_FLASH_PRELOAD, 2, 1),
                "reply": nack(protocol.RESP_FLASH_PRELOAD, 2, 1, 1),
            }),
        },
        "raw_recovery": {
            **encode_hex({
                "diagnostic_query": command(protocol.CMD_FLASH_SLOT_DETAIL, 0xFF),
                "read_failure": reply(detail, 0xFF, 4, 1),
                "unknown_version": reply(detail, 0xFF, 8, 0x7E),
                "legacy_decrypt_refusal": reply(detail, 0xFF),
                "reinitialize_refusal": nack(reinit_echo),
            }),
            "map_change": {
                "assumption": (
                    "The raw geometry is unchanged. Only the stored map byte reproduces the "
                    "recorded identity. The owner authorizes confirmation after the prepare reply."
                ),
                "current_map": f"{current_map:02X}",
                "stored_map": f"{stored_map:02X}",
                **encode_hex({
                    "diagnostic_reply": reply(detail, 0xFF, 2, stored_map),
                    "reinitialize_prepare": command(reinit, 0, 2, stored_map),
                    "reinitialize_prepare_ack": reply(reinit_echo, 0) + token,
                    "reinitialize_confirm": command(reinit, 1) + token,
                    "reinitialize_confirm_ack": reply(reinit_echo, 1),
                }),
            },
        },
    }


def decode_diagnostic(packet):
    prefix = reply(protocol.RESP_FLASH_SLOT_DETAIL, 0xFF)
    if len(packet) != 5 or packet[:3] != prefix:
        raise ValueError("invalid diagnostic framing")
    reason, argument = packet[3:]
    if (
        (reason in (0, 1, 3, 5, 6, 7) and argument == 0)
        or reason == 2
        or (reason == 4 and 1 <= argument <= 5)
        or (reason == 8 and argument not in (1, 2, 0xFF))
    ):
        return reason, argument
    raise ValueError("invalid diagnostic reason or argument")


def named_refusals():
    return {
        "malformed_preload": nack(protocol.RESP_FLASH_PRELOAD),
        "arm_conflict_drive": nack(protocol.RESP_DRIVE_WRITE_START,
                                   protocol.OD_ERR_DRIVE_STORE_REFUSED, MODE),
        "arm_conflict_direct": nack(protocol.RESP_DIRECT_WRITE_START_ACK, protocol.OD_ERR_STORE_FAILED, 0),
        "arm_conflict_pipe": nack(protocol.CMD_PIPE_WRITE_START & 0xFF, protocol.OD_ERR_STORE_FAILED, 0),
    }


def replace_byte(data, offset, value):
    return data[:offset] + bytes((value,)) + data[offset + 1:]


def negative_starts(fixture):
    plain, compressed = fixture.start(False), fixture.start(True)
    return {
        "missing_digest": plain[:-4],
        "extra_plain_byte": plain + b"\x00",
        "nonzero_refresh": replace_byte(plain, 3, 1),
        "unmarked": replace_byte(plain, 4, 0),
        "forbidden_flag": replace_byte(plain, 4, STORE_ONLY | protocol.DRIVE_WRITE_FLAG_PIPELINED),
        "wrong_h": replace_byte(plain, 5, HEAD + 1),
        "wrong_m": replace_byte(plain, 2, MODE + 1),
        "wrong_p": replace_byte(plain, 6, fixture.passes + 1),
        "wrong_compressed_t": replace_byte(compressed, 7, compressed[7] + 1),
        "extra_compressed_byte": compressed + b"\x00",
        "truncated_compressed": compressed[:-1],
    }


def negative_streams(fixture):
    stream = fixture.compressed
    dictionary_encoder = zlib.compressobj(level=6, wbits=9, zdict=b"fixture dictionary")
    return {
        "window_15": encode_zlib(fixture.payload, window_bits=15),
        "dictionary": dictionary_encoder.compress(fixture.payload) + dictionary_encoder.flush(),
        "bad_fcheck": replace_byte(stream, 1, stream[1] ^ 1),
        "bad_adler": replace_byte(stream, len(stream) - 1, stream[-1] ^ 1),
        "truncated": stream[:-1],
        "trailing": stream + b"\x00",
        "concatenated": stream + stream,
        "short_output": encode_zlib(fixture.payload[:-1]),
        "excess_output": encode_zlib(fixture.payload + b"\x00"),
    }


def negative_reservations(fixture):
    header = fixture.card_header(reservation=True)
    return {
        "zero_header": bytes(CARD_HEADER_SIZE),
        "bad_crc": replace_byte(header, 36, header[36] ^ 1),
        "wrong_head_with_valid_crc": with_crc(replace_byte(header[:36], 19, HEAD + 1)),
        "one_pass_with_valid_crc": with_crc(replace_byte(header[:36], 25, 1)),
        "nonzero_d_with_valid_crc": with_crc(replace_byte(header[:36], 20, 1)),
        "changed_k_with_valid_crc": with_crc(replace_byte(header[:36], 32, header[32] ^ 1)),
        "committed_header": fixture.card_header(reservation=False),
    }


def negative_acks(fixture):
    wire = fixture.exchange()
    return {
        "arm_ack": wire["arm"][:3],
        "restart_arm_ack": wire["arm_ack"],
        "start_ack": wire["start_ack"] + b"\x00",
        "data_ack": wire["end_ack"],
        "end_ack": wire["end_ack"] + wire["completed"],
        "completed": wire["commit_failed"],
    }


def encode_hex(items):
    return {name: data.hex(" ").upper() for name, data in items.items()}


def make_vectors(fixture):
    wire = encode_hex(fixture.exchange())
    return {
        "live_drive_2_12": encode_hex(live_errors()),
        "standalone_transactions": standalone_transactions(),
        "fixture": {
            "qualification": "test-only transport fixture",
            "preset": "Firmware_Unified/panels/generated/drive_presets.json",
            "panel_ic_type": PANEL_ID,
            "display_instance": INSTANCE,
            "binding": BINDING,
            "head": HEAD,
            "raw_slot_count": HEAD + fixture.passes,
            "mode": MODE,
            "scheme": fixture.scheme,
            "width": fixture.width,
            "height": fixture.height,
            "lut_slots": list(fixture.lut_slots),
            "base_identity": fixture.identity.hex(" ").upper(),
            "pass_count": fixture.passes,
            "frame_bytes": fixture.frame_size,
            "total_bytes": fixture.total,
            "glass_limits": [fixture.glass_low, fixture.glass_high],
            "test_sensor_margins": {"low": ERROR_LOW, "high": ERROR_HIGH},
            "sensor_limits": [fixture.sensor_low, fixture.sensor_high],
            "digest_d_crc32": f"{fixture.digest:08X}",
            "fingerprint_k_crc32": f"{fixture.key:08X}",
            "fingerprint_k_input": fingerprint_input(fixture.identity, fixture.packets).hex(" ").upper(),
            "plain_frames": [
                {"hex_byte": f"{value:02X}", "count": fixture.frame_size}
                for value in FRAME_VALUES
            ],
            ENCODED_FIELD: fixture.compressed.hex(" ").upper(),
        },
        "wire": wire,
        "raw_headers_in_member_order": [
            fixture.raw_header(part).hex(" ").upper() for part in range(fixture.passes)
        ],
        "sd": {
            "path": CARD_PATH,
            "file_bytes": CARD_HEADER_SIZE + fixture.total,
            "restart_offset": CARD_HEADER_SIZE,
            **encode_hex({
                "committed_header": fixture.card_header(False),
                "reservation_header": fixture.card_header(True),
            }),
        },
        "negative": {
            "named_refusals": encode_hex(named_refusals()),
            "host_ack_reject_by_expected_reply": encode_hex(negative_acks(fixture)),
            "named_start_reject": encode_hex(negative_starts(fixture)),
            "compressed_data_reject": encode_hex(negative_streams(fixture)),
            "reservation_header_reject": encode_hex(negative_reservations(fixture)),
            "start_rejected_without_streaming": wire["start_compressed"],
            "same_length_payload_change": {
                "byte_offset": fixture.frame_size,
                "hex_byte": "00",
                "completion": wire["commit_failed"],
            },
            "restart_rejected_if_path": f"/OD/{HEAD + 1:03}.ODF",
            "restart_rejected_if_file_bytes": CARD_HEADER_SIZE - 1 + fixture.total,
        },
        "panel_inputs": fixture.panel_inputs,
    }


def check_saved_vectors(fixture, saved):
    expected = make_vectors(fixture)
    # Deflate encoders can choose different blocks for the same input.
    stream = bytes.fromhex(saved["fixture"].pop(ENCODED_FIELD))
    del expected["fixture"][ENCODED_FIELD]
    if stream[:2] != bytes.fromhex("18 95") or fixture.decode_data(stream, True) != fixture.payload:
        raise ValueError("saved zlib stream differs from the worked render or header")
    invalid_streams = saved["negative"].pop("compressed_data_reject")
    if invalid_streams.keys() != expected["negative"].pop("compressed_data_reject").keys():
        raise ValueError("saved zlib rejection cases differ from the generated set")
    for name, encoded in invalid_streams.items():
        data = bytes.fromhex(encoded)
        try:
            fixture.decode_data(data, True)
        except ValueError:
            continue
        raise ValueError(f"saved zlib rejection case was accepted: {name}")
    if saved != expected:
        raise ValueError("fixed bytes or metadata differ from the generated vectors")


class TestDriveVectors(unittest.TestCase):
    def setUp(self):
        self.saved = json.loads(VECTOR_FILE.read_text(encoding="utf-8"))
        self.fixture = Fixture(self.saved["panel_inputs"])

    def test_saved_vectors(self):
        check_saved_vectors(self.fixture, self.saved)

    def test_worked_sizes_checksums_and_limits(self):
        f = self.fixture
        self.assertEqual((f.frame_size, f.total), (16128, 48384))
        self.assertEqual((len(f.payload), f.digest, f.key), (48384, 0x358DDA0C, 0x9A02D9FC))
        self.assertEqual(f.lut_slots, bytes((0, 1, 1)))
        self.assertEqual((f.glass_low, f.glass_high, f.sensor_low, f.sensor_high), (18, 30, 20, 29))

    def test_compressed_and_plain_finish_with_identical_stored_bytes(self):
        f = self.fixture
        self.assertEqual(f.compressed[:2], bytes.fromhex("18 95"))
        second_encoder = encode_zlib(f.payload, level=1)
        for name, start, data in (
            ("plain", f.start(False), f.payload),
            ("level 6", f.start(True), f.compressed),
            ("level 1", f.start(True), second_encoder),
        ):
            with self.subTest(name=name):
                self.assertEqual(f.finish(start, data), b"\x00\x73")
                pixels = f.decode_data(data, bool(start[4] & COMPRESSED))
                self.assertEqual(pixels, f.payload)
                self.assertEqual(f.card_header(False) + pixels, f.card_header(False) + f.payload)

    def test_saved_vectors_accept_a_different_deflate_encoding(self):
        f = self.fixture
        encoder = zlib.compressobj(level=6, wbits=-9, strategy=zlib.Z_FIXED)
        deflate = encoder.compress(f.payload) + encoder.flush()
        alternative = bytes.fromhex("18 95") + deflate + struct.pack(">I", zlib.adler32(f.payload))
        self.assertNotEqual(alternative, f.compressed)
        saved = make_vectors(f)
        saved["fixture"][ENCODED_FIELD] = alternative.hex(" ").upper()
        check_saved_vectors(f, saved)

    def test_restart_rewrites_all_payload_from_byte_zero(self):
        f = self.fixture
        file = f.card_header(True) + b"\xff" * f.total
        self.assertEqual(len(file), 48424)
        offset = f.restart_offset(CARD_PATH, file)
        self.assertEqual(offset, 40)
        compressed, declared_digest = f.decode_start(f.start(True))
        resumed = f.decode_data(f.compressed, compressed)
        candidate = bytearray(file)
        candidate[offset:offset + len(resumed)] = resumed
        self.assertEqual(crc32(candidate[offset:]), declared_digest)
        candidate[:offset] = f.card_header(False)
        self.assertEqual(candidate, f.card_header(False) + f.payload)

    def test_reject_wrong_or_inexact_reply(self):
        for name, invalid in self.saved["negative"]["host_ack_reject_by_expected_reply"].items():
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.fixture.check_ack(name, bytes.fromhex(invalid))
            self.fixture.check_ack(name, bytes.fromhex(self.saved["wire"][name]))

    def test_reject_bad_start(self):
        f = self.fixture
        negative = self.saved["negative"]
        for name, packet in negative["named_start_reject"].items():
            with self.subTest(name=name), self.assertRaises(ValueError):
                f.decode_start(bytes.fromhex(packet))
        with self.assertRaises(ValueError):
            f.decode_start(bytes.fromhex(negative["start_rejected_without_streaming"]), streaming=False)
        plain = bytes.fromhex(self.saved["wire"]["start_plain"])
        self.assertEqual(f.decode_start(plain, streaming=False), (False, f.digest))
        self.assertEqual(f.decode_start(plain[:-4] + bytes(4)), (False, 0))

    def test_reject_short_and_excess_plain_data(self):
        f = self.fixture
        for data in (f.payload[:-1], f.payload + b"\x00"):
            with self.subTest(length=len(data)), self.assertRaises(ValueError):
                f.decode_data(data, compressed=False)

    def test_wrong_digest_fails_commit_for_either_transport(self):
        f = self.fixture
        change = self.saved["negative"]["same_length_payload_change"]
        altered = replace_byte(f.payload, change["byte_offset"], int(change["hex_byte"], 16))
        for compression, data in (("plain", altered), ("compressed", encode_zlib(altered))):
            with self.subTest(compression=compression):
                start = bytes.fromhex(self.saved["wire"][f"start_{compression}"])
                self.assertEqual(f.finish(start, data), bytes.fromhex(change["completion"]))

    def test_reject_bad_reservation(self):
        f = self.fixture
        negative = self.saved["negative"]
        for name, header in negative["reservation_header_reject"].items():
            with self.subTest(name=name), self.assertRaises(ValueError):
                f.restart_offset(CARD_PATH, bytes.fromhex(header) + f.payload)
        reserved_file = bytes.fromhex(self.saved["sd"]["reservation_header"]) + f.payload
        with self.assertRaises(ValueError):
            f.restart_offset(negative["restart_rejected_if_path"], reserved_file)
        with self.assertRaises(ValueError):
            f.restart_offset(CARD_PATH, reserved_file[:negative["restart_rejected_if_file_bytes"]])

    def test_diagnostic_rejects_legacy_refusal_and_malformed_replies(self):
        recovery = self.saved["standalone_transactions"]["raw_recovery"]
        map_change = recovery["map_change"]
        current_map = int(map_change["current_map"], 16)
        stored_map = int(map_change["stored_map"], 16)
        self.assertNotEqual(current_map, stored_map)
        expected = {
            map_change["diagnostic_reply"]: (2, stored_map),
            recovery["read_failure"]: (4, 1),
            recovery["unknown_version"]: (8, 0x7E),
        }
        for packet, fields in expected.items():
            with self.subTest(packet=packet):
                self.assertEqual(decode_diagnostic(bytes.fromhex(packet)), fields)
        legacy = recovery["legacy_decrypt_refusal"]
        for packet in (legacy, legacy + " 02", legacy + " 00 01", legacy + " 08 01"):
            with self.subTest(packet=packet), self.assertRaises(ValueError):
                decode_diagnostic(bytes.fromhex(packet))

    def test_fingerprint_binds_referenced_bytes_only(self):
        f = self.fixture
        self.assertNotEqual(fingerprint(f.identity, f.packets, binding=1), f.key)
        for kind, body in f.packets:
            packets = [(other_kind, other_body) for other_kind, other_body in f.packets
                       if (other_kind, other_body) != (kind, body)]
            if kind == LUT and body[1] in f.lut_slots:
                with self.subTest(slot=body[1]), self.assertRaises(KeyError):
                    fingerprint(f.identity, packets)
            if kind == CALIBRATION or (kind == LUT and body[1] not in f.lut_slots):
                with self.subTest(kind=kind, record=body[:2].hex()):
                    self.assertEqual(fingerprint(f.identity, packets), f.key)


def check_preset(path, frozen_panel):
    generated = json.loads(path.read_text(encoding="utf-8"))
    panel = generated["panels"][f"0x{PANEL_ID:04X}"]
    fields = ("width", "height", "color_scheme")
    inputs = {name: panel[name] for name in fields}
    inputs["packets"] = [
        {"id": row["id"], "body_hex": row["body_hex"]} for row in panel["packets"]
    ]
    if inputs != frozen_panel:
        raise ValueError(f"frozen panel inputs differ from {path} for panel 0x{PANEL_ID:04X}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--write", action="store_true", help="regenerate the JSON from its frozen panel inputs"
    )
    parser.add_argument("--preset", type=Path, help="check the frozen inputs against a drive preset JSON file")
    args, unittest_args = parser.parse_known_args()
    if args.preset or args.write:
        saved = json.loads(VECTOR_FILE.read_text(encoding="utf-8"))
        if args.preset:
            try:
                check_preset(args.preset, saved["panel_inputs"])
            except (OSError, KeyError, TypeError, ValueError) as error:
                parser.error(str(error))
        if args.write:
            fixture = Fixture(saved["panel_inputs"])
            VECTOR_FILE.write_text(json.dumps(make_vectors(fixture), indent=2) + "\n", encoding="utf-8")
    unittest.main(argv=[sys.argv[0]] + unittest_args)
