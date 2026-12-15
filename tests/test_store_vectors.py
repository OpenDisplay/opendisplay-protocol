#!/usr/bin/env python3
"""Check store wire vectors with an independent, fixture-only codec and peer."""

from dataclasses import dataclass, replace
import json
from pathlib import Path
import re
import struct
import sys
import zlib
from typing import Optional, Tuple
import unittest


HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "src"))

import opendisplay_protocol as protocol


def packet(hex_string):
    return bytes.fromhex(hex_string)


def pack(format_string, fields):
    values = [packet(value) if isinstance(value, str) else value for value in fields]
    return struct.pack(format_string, *values)


def exact_unpack(format_string, data):
    try:
        return struct.unpack(format_string, data)
    except struct.error as error:
        raise ValueError("wrong packet length") from error


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def legacy_geometry(info):
    require(info[:2] == b"\x00\x47" and len(info) >= 12, "invalid FLASH_INFO ACK")
    mounted, slots, stride, capacity = struct.unpack_from("<BBII", info, 2)
    return mounted, slots, stride, capacity, info[12] if len(info) >= 13 else 0


def legacy_slots(reply, start, expected_count):
    require(reply[:2] == b"\x00\x48" and len(reply) >= 3, "invalid FLASH_LIST ACK")
    require(reply[2] == expected_count, "short page")
    records = reply[3:]
    require(len(records) == reply[2] * 6, "wrong page length")
    entries = tuple(struct.iter_unpack("<BBI", records))
    require(all(row[0] == start + i for i, row in enumerate(entries)), "wrong slot indexes")
    return entries


REF = "<B8s"
SUBCOMMANDS = {
    "LIST": ("<BB", "<HBB"),
    "INFO": ("<B", "<BBBBHBIIII8s"),
    "SLOT_LIST": (REF + "BB", REF + "BB"),
    "SLOT_DETAIL": (REF + "B", REF + "BBBBBBBBIIbb"),
    "ADOPT": (REF, REF),
    "INITIALIZE": (REF + "BB", REF),
    "WRITE_START": (REF + "BBII2s", REF + "B2s"),
    "DISPLAY": (REF + "BII", REF + "B"),
    "ERASE": (REF + "BBII", REF + "B"),
    "ERASE_ALL": (REF, REF),
}
VARIABLE_REQUESTS = {"WRITE_START"}
VARIABLE_REPLIES = {"LIST", "SLOT_LIST", "WRITE_START"}
REFERENCE_REQUESTS = {
    "SLOT_LIST", "SLOT_DETAIL", "ADOPT", "INITIALIZE",
    "WRITE_START", "DISPLAY", "ERASE", "ERASE_ALL",
}
OWNER_ONLY = {
    "ADOPT", "INITIALIZE", "WRITE_START",
    "DISPLAY", "ERASE", "ERASE_ALL",
}
IMAGE_OPERATIONS = {"WRITE_START", "DISPLAY", "ERASE", "ERASE_ALL"}
ERRORS = (
    "MALFORMED", "UNSUPPORTED", "UNKNOWN_STORE", "UNAVAILABLE", "STALE",
    "FORBIDDEN", "BUSY", "CONFLICT", "CAPACITY", "IO", "CONFIRMATION", "MTU",
)
KNOWN_STATES = (protocol.OD_STORE_STATE_ABSENT, protocol.OD_STORE_STATE_BLANK,
                protocol.OD_STORE_STATE_FOREIGN, protocol.OD_STORE_STATE_INCOMPATIBLE,
                protocol.OD_STORE_STATE_AVAILABLE, protocol.OD_STORE_STATE_READ_ONLY,
                protocol.OD_STORE_STATE_UNKNOWN)
ZERO_BINDING = bytes(8)
INITIALIZABLE_STATES = (protocol.OD_STORE_STATE_BLANK, protocol.OD_STORE_STATE_FOREIGN,
                        protocol.OD_STORE_STATE_INCOMPATIBLE)


def split_fields(format_string, data, has_tail):
    size = struct.calcsize(format_string)
    if has_tail:
        return exact_unpack(format_string, data[:size]) + (data[size:],)
    return exact_unpack(format_string, data)


def encoded_fields(format_string, fields, has_tail):
    if has_tail:
        return pack(format_string, fields[:-1]) + packet(fields[-1])
    return pack(format_string, fields)


def subcode(name):
    return getattr(protocol, "OD_STORE_" + name)


def error_code(name):
    return getattr(protocol, "OD_ERR_STORE_" + name)


class Rejection(ValueError):
    def __init__(self, reason):
        super().__init__(reason)
        self.code = error_code(reason)


def validate_start(fields):
    _, _, slot, guard, digest, group, opcode_bytes, body = fields
    opcode, = exact_unpack(">H", opcode_bytes)
    if guard == protocol.OD_STORE_GUARD_EMPTY:
        require(not (digest or group), "EMPTY forbids old image metadata")
    elif guard == protocol.OD_STORE_GUARD_EXACT:
        require(not group and opcode != protocol.CMD_DRIVE_WRITE_START, "EXACT is ordinary only")
    elif guard == protocol.OD_STORE_GUARD_RESTART:
        require(not digest and opcode == protocol.CMD_DRIVE_WRITE_START, "RESTART is named only")
    else:
        raise Rejection("MALFORMED")
    if opcode == protocol.CMD_DIRECT_WRITE_START:
        if len(body) not in (0, 4):
            raise Rejection("MALFORMED")
    elif opcode == protocol.CMD_PIPE_WRITE_START:
        version, flags, _, _, _, _ = exact_unpack("<BBBBHI", body[:10])
        require(version == protocol.PIPE_VERSION
                and not flags & ~(protocol.PIPE_FLAG_COMPRESSED | protocol.PIPE_FLAG_PARTIAL),
                "invalid PIPE header")
        if flags & protocol.PIPE_FLAG_PARTIAL:
            exact_unpack("<IHHHH", body[10:])
            raise Rejection("UNSUPPORTED")
        require(len(body) == 10, "wrong full PIPE length")
    elif opcode == protocol.CMD_DRIVE_WRITE_START:
        if len(body) >= 5 and not body[2] & protocol.DRIVE_WRITE_FLAG_STORE_ONLY:
            raise Rejection("UNSUPPORTED")
        if len(body) not in (9, 13):
            raise Rejection("MALFORMED")
        _, refresh, flags, head, _ = body[:5]
        if (refresh or head != slot or flags != (0x21 if len(body) == 13 else 0x20)):
            raise Rejection("MALFORMED")
    else:
        raise Rejection("UNSUPPORTED")


def decode_request(frame):
    require(frame[:2] == struct.pack(">H", protocol.CMD_STORE), "wrong request opcode")
    if len(frame) < 3:
        raise Rejection("MALFORMED")
    name = next((name for name in SUBCOMMANDS if frame[2] == subcode(name)), None)
    if name is None:
        raise Rejection("UNSUPPORTED")
    try:
        fields = split_fields(SUBCOMMANDS[name][0], frame[3:], name in VARIABLE_REQUESTS)
        if name in REFERENCE_REQUESTS:
            require(fields[0] != 0xFF and fields[1] != ZERO_BINDING, "invalid reference")
        if name == "INFO":
            require(fields[0] != 0xFF, "reserved store ID")
        if name in ("LIST", "SLOT_LIST"):
            limit = fields[3] if name == "SLOT_LIST" else fields[1]
            require(1 <= limit <= protocol.OD_STORE_PAGE_MAX, "invalid page limit")
        if name in ("SLOT_DETAIL", "WRITE_START", "DISPLAY", "ERASE"):
            require(fields[2] < 240, "reserved slot index")
        if name == "WRITE_START":
            validate_start(fields)
        if name == "INITIALIZE":
            require(fields[2] in INITIALIZABLE_STATES, "invalid expected state")
            require(not fields[3] & ~protocol.OD_STORE_INITIALIZE_SCRUB, "reserved option bits")
    except Rejection:
        raise
    except ValueError as error:
        raise Rejection("MALFORMED") from error
    return name, fields


def check_reply_body(name, request, fields):
    if name in REFERENCE_REQUESTS:
        require(fields[0] == request[0], "wrong store")
        if name in ("ADOPT", "INITIALIZE"):
            require(fields[1] not in (ZERO_BINDING, request[1]), "missing new binding")
        else:
            require(fields[1] == request[1], "wrong media binding")
    if name == "LIST":
        start, limit = request
        _, cursor, count, ids = fields
        require(len(ids) == count <= limit, "wrong number of store IDs")
        require(list(ids) == sorted(set(ids)), "IDs must strictly increase")
        require(all(start <= ident < 255 for ident in ids), "ID outside requested range")
        require(cursor == 255 or (count and cursor == ids[-1] + 1), "invalid list cursor")
    elif name == "INFO":
        ident, backend, _, state, flags, slots, frame_bytes, stride, region, erase, binding = fields
        require(ident == request[0] and slots <= 240, "invalid INFO echo or slot count")
        adopted = bool(flags & protocol.OD_STORE_FLAG_ADOPTED)
        media_writes = (protocol.OD_STORE_FLAG_WRITE_DIRECT | protocol.OD_STORE_FLAG_WRITE_PIPE
                        | protocol.OD_STORE_FLAG_WRITE_NAMED | protocol.OD_STORE_FLAG_ERASE
                        | protocol.OD_STORE_FLAG_ERASE_ALL)
        if binding == ZERO_BINDING:
            require(not flags & ~protocol.OD_STORE_FLAG_LEGACY, "qualified flags without a binding")
        if state == protocol.OD_STORE_STATE_AVAILABLE:
            require(adopted, "available store requires adoption")
        if state == protocol.OD_STORE_STATE_READ_ONLY:
            require(not flags & media_writes, "read-only store advertised writes")
        if not adopted:
            require(not flags & (media_writes | protocol.OD_STORE_FLAG_DISPLAY),
                    "unadopted store advertised qualified image operations")
        legacy = protocol.OD_STORE_FLAG_LEGACY
        initialize = protocol.OD_STORE_FLAG_INITIALIZE
        if state in (protocol.OD_STORE_STATE_ABSENT, protocol.OD_STORE_STATE_UNKNOWN) \
                or state not in KNOWN_STATES:
            require(not flags & ~legacy, "unavailable state advertised operations")
        if state in (protocol.OD_STORE_STATE_FOREIGN, protocol.OD_STORE_STATE_BLANK,
                     protocol.OD_STORE_STATE_INCOMPATIBLE):
            require(not flags & ~(legacy | initialize), "unusable layout advertised image operations")
        if backend == protocol.OD_STORE_BACKEND_SD:
            require(not (stride or region or erase), "SD store supplied raw geometry")
            require(not flags & initialize, "SD store advertised raw initialization")
        if state == protocol.OD_STORE_STATE_ABSENT:
            require(not (slots or frame_bytes or stride or region or erase) and binding == ZERO_BINDING,
                    "absent store cannot have qualified geometry")
    elif name == "SLOT_LIST":
        _, _, start, limit = request
        _, _, start_echo, count, records = fields
        require(start_echo == start and len(records) == count * 6 and count <= limit,
                "invalid slot page length or start")
        require(all(index == start + offset for offset, (index, _, _) in
                    enumerate(struct.iter_unpack("<BBI", records))), "slot page out of sequence")
    elif name in ("SLOT_DETAIL", "DISPLAY", "ERASE", "WRITE_START"):
        require(fields[2] == request[2], "wrong slot")
        if name == "WRITE_START":
            opcode, = exact_unpack(">H", request[-2])
            require(fields[3] == request[-2], "wrong nested START echo")
            if opcode == protocol.CMD_DIRECT_WRITE_START:
                require(not fields[4], "unexpected direct START ACK payload")
            elif opcode == protocol.CMD_PIPE_WRITE_START:
                exact_unpack("<BBBHB", fields[4])
            elif opcode == protocol.CMD_DRIVE_WRITE_START:
                require(fields[4] == bytes((request[-1][0], request[-1][4], 0x7F)),
                        "wrong named START ACK")


def decode_reply(name, request, frame):
    if frame is None:
        return "timeout", None
    ack = bytes((protocol.RESP_ACK, protocol.RESP_STORE))
    nack = bytes((protocol.RESP_NACK, protocol.RESP_STORE))
    expected_sub = subcode(name)
    require(frame[:2] in (ack, nack), "wrong status or opcode")
    if frame == ack + bytes((protocol.RESP_AUTH_REQUIRED,)):
        return "auth", None
    gate_codes = (0, protocol.OD_SEC_NACK_RECORD, protocol.OD_SEC_NACK_REPLAY,
                  protocol.OD_SEC_NACK_INTEGRITY, protocol.OD_GATE_CLAIM_MODE, 0xFE)
    if len(frame) == 3 and frame[:2] == nack and frame[2] in gate_codes:
        return "gate", frame[2]
    if frame == nack and name == "LIST":
        return "unsupported", None
    if frame[:2] == nack:
        require(len(frame) == 4 and frame[3] == expected_sub, "unmatched application NACK")
        return "refusal", frame[2]
    require(len(frame) >= 3 and frame[2] == expected_sub, "wrong application ACK")
    fields = split_fields(SUBCOMMANDS[name][1], frame[3:], name in VARIABLE_REPLIES)
    check_reply_body(name, request, fields)
    return "ack", fields


@dataclass
class Peer:
    owner: bool = True
    reachable: bool = True
    configured: bool = True
    adopted: bool = True
    busy: bool = False
    io_failure: bool = False
    can_persist: bool = True
    session: int = 1
    offer: Optional[Tuple[int, Tuple[int, bytes]]] = None
    same_initialization_evidence: bool = True
    compatible_layout: bool = True
    sd_store: bool = False
    store_state: int = protocol.OD_STORE_STATE_BLANK
    continuity_uncertain: bool = False
    lock_continuity_lost: bool = False
    invalidated: bool = False
    mtu: int = 256
    binding: bytes = packet("11 22 33 44 55 66 77 88")
    digest: int = 0x10203040
    group: int = 0x507090A0
    slot_count: int = 240
    slot_state: int = 0xFC
    display_availability: int = 0
    writable_empty_slot: bool = True
    matching_sd_reservation: bool = True

    def reconnect(self, session, binding):
        self.session = session
        self.binding = binding
        self.offer = None

    def info(self, reference=None, initialize=False):
        """Every gated INFO clears the offer; only an ACK with INITIALIZE set grants a new one.
        A refused INFO is reference=None."""
        self.offer = (self.session, reference) if reference is not None and initialize else None

    def info_from_state(self, store_id):
        """INFO sets INITIALIZE only for a reachable raw store in an initializable
        state that is not a current adoption."""
        initialize = (self.reachable and not self.sd_store
                      and not self.compatible_layout and self.store_state in INITIALIZABLE_STATES)
        self.info((store_id, self.binding), initialize)
        return initialize

    def sleep(self):
        self.offer = None

    def invalidate(self):
        self.invalidated = True
        raise Rejection("STALE")

    def request(self, frame):
        sub = frame[2] if len(frame) >= 3 else None
        if not self.owner and sub in {subcode(name) for name in OWNER_ONLY}:
            raise Rejection("FORBIDDEN")
        try:
            name, fields = decode_request(frame)
        except Rejection:
            if sub == subcode("INITIALIZE"):
                self.take_offer()
            raise
        self.admit(name, fields)

    def take_offer(self):
        offer, self.offer = self.offer, None
        if offer is None or offer[0] != self.session:
            return None
        return offer[1]

    def admit(self, name, fields):
        if name in OWNER_ONLY and not self.owner:
            raise Rejection("FORBIDDEN")
        if not self.configured and name == "INFO":
            raise Rejection("UNKNOWN_STORE")
        if name not in REFERENCE_REQUESTS:
            return
        offer = self.take_offer() if name == "INITIALIZE" else None
        if not self.configured:
            raise Rejection("STALE")
        if fields[1] != self.binding or self.invalidated:
            raise Rejection("STALE")
        if not self.reachable:
            if name == "INITIALIZE" and self.continuity_uncertain:
                self.invalidate()
            raise Rejection("UNAVAILABLE")
        if name in IMAGE_OPERATIONS and not self.adopted:
            raise Rejection("FORBIDDEN")
        if name == "INITIALIZE" and self.sd_store:
            raise Rejection("UNSUPPORTED")
        if self.busy and name in IMAGE_OPERATIONS | {"ADOPT", "INITIALIZE"}:
            raise Rejection("BUSY")
        if name == "INITIALIZE":
            if self.lock_continuity_lost:
                self.invalidate()
            if self.io_failure:
                raise Rejection("IO")
            if not self.same_initialization_evidence:
                self.invalidate()
        if name in ("SLOT_DETAIL", "WRITE_START", "DISPLAY", "ERASE") and fields[2] >= self.slot_count:
            raise Rejection("CONFLICT")
        if self.io_failure and name == "SLOT_LIST":
            raise Rejection("IO")
        if name == "ADOPT":
            if self.adopted:
                raise Rejection("CONFLICT")
            if not self.can_persist:
                raise Rejection("CAPACITY")
        if name == "INITIALIZE":
            if self.compatible_layout:
                raise Rejection("CONFLICT")
            if fields[2] != self.store_state:
                raise Rejection("CONFLICT")
            if offer != fields[:2]:
                raise Rejection("CONFIRMATION")
        if name == "ERASE":
            if self.slot_state in (0xF8, 0xFF) or fields[3:] != (self.slot_state, self.digest, self.group):
                raise Rejection("CONFLICT")
        if name == "DISPLAY":
            if fields[3:] != (self.digest, self.group):
                raise Rejection("CONFLICT")
            if self.display_availability in range(3, 7):
                raise Rejection("UNAVAILABLE")
            if self.display_availability not in (0, 8):
                raise Rejection("CONFLICT")
        if name == "WRITE_START":
            _, _, _, guard, digest, group, _, _ = fields
            if guard == protocol.OD_STORE_GUARD_EMPTY and not self.writable_empty_slot:
                raise Rejection("CONFLICT")
            if guard == protocol.OD_STORE_GUARD_EXACT and (digest != self.digest or self.group):
                raise Rejection("CONFLICT")
            if guard == protocol.OD_STORE_GUARD_RESTART:
                if not self.matching_sd_reservation or group != self.group:
                    raise Rejection("CONFLICT")
        if name == "SLOT_DETAIL" and self.mtu < 50:
            raise Rejection("MTU")


PEER_CHANGES = {
    "unknown": {"configured": False},
    "temporary_down": {"reachable": False},
    "removed": {"reachable": False, "binding": ZERO_BINDING},
    "new_session": {"binding": packet("A1 22 33 44 55 66 77 88")},
    "new_incarnation": {"binding": packet("11 22 33 44 C5 66 77 88")},
    "unadopted": {"adopted": False},
    "changed_slot": {"digest": 0x10203041},
    "non_owner": {"owner": False},
    "unclaimed": {"owner": False},
    "mark_pages_full": {"can_persist": False, "adopted": False},
    "adopted": {"adopted": True},
    "changed_slot_state": {"slot_state": 0xF8},
    "changed_group": {"group": 0x507090A1},
    "occupied": {"writable_empty_slot": False},
    "changed_ordinary_slot": {"digest": 0x10203041, "group": 0},
    "not_sd_reservation": {"binding": packet("21 32 43 54 65 76 87 98"),
                           "matching_sd_reservation": False},
    "no_offer": {"offer": None, "compatible_layout": False},
    "sd_initialize": {"sd_store": True, "compatible_layout": False},
    "changed_format_sector": {"same_initialization_evidence": False, "compatible_layout": False},
    "compatible_layout": {"compatible_layout": True},
    "display_identification_pending": {"display_availability": 5},
    "busy": {"busy": True, "adopted": False},
    "read_error": {"io_failure": True},
    "small_mtu": {"mtu": 49},
    "one_slot": {"slot_count": 1},
    "one_busy_slot": {"slot_count": 1, "busy": True},
}


def encode_mark(kind, device, nonce, medium, bind, reset=bytes(8)):
    body = struct.pack("<IBBH16s8s16sI8s", protocol.OD_STORE_MARK_MAGIC, protocol.OD_STORE_MARK_VERSION,
                       kind, 0, device, nonce, medium, bind, reset)
    return body + struct.pack("<I", zlib.crc32(body))


def decode_mark(data):
    require(len(data) == protocol.OD_STORE_MARK_SIZE, "wrong mark length")
    magic, version, kind, zero, device, nonce, medium, bind, reset, crc = struct.unpack(
        "<IBBH16s8s16sI8sI", data)
    require(magic == protocol.OD_STORE_MARK_MAGIC and version == protocol.OD_STORE_MARK_VERSION,
            "wrong mark magic or version")
    require(kind in (protocol.OD_STORE_MARK_ADOPTED, protocol.OD_STORE_MARK_RESETTING), "wrong mark kind")
    require(not zero and nonce != bytes(8), "wrong mark reserved bytes or nonce")
    # The reset field is zero in an ADOPTED mark and the nonzero reset identifier in a RESETTING mark.
    require((reset == bytes(8)) == (kind == protocol.OD_STORE_MARK_ADOPTED), "wrong mark reset field")
    require(crc == zlib.crc32(data[:60]), "wrong mark CRC")
    return kind, device, nonce, medium, bind, reset


def mark_adopts(data, device, live_medium, live_bind):
    try:
        kind, owner, _, medium, bind, _ = decode_mark(data)
    except ValueError:
        return False
    return (kind == protocol.OD_STORE_MARK_ADOPTED and owner == device
            and medium == live_medium and bind == live_bind)


def card_mark_adopts(mark_file, device, live_medium, live_bind):
    """/OD/OWNER.ODM: exactly one mark; any other length is invalid."""
    return len(mark_file) == protocol.OD_STORE_MARK_SIZE and mark_adopts(mark_file, device, live_medium, live_bind)


def resume_touches_card(mark_file, device, reset_id, live_medium, live_bind):
    """Boot resume of a factory reset touches only a card carrying this reset's RESETTING mark."""
    if len(mark_file) != protocol.OD_STORE_MARK_SIZE:
        return False
    try:
        kind, owner, _, medium, bind, reset = decode_mark(mark_file)
    except ValueError:
        return False
    return (kind == protocol.OD_STORE_MARK_RESETTING and owner == device and reset == reset_id
            and medium == live_medium and bind == live_bind)


def mark_pages(sector):
    size = protocol.OD_STORE_MARK_PAGE_SIZE
    return {page: bytes(sector[page * size:(page + 1) * size])
            for page in range(protocol.OD_STORE_MARK_PAGE_FIRST, protocol.OD_STORE_MARK_PAGE_LAST + 1)}


def page_mark(data):
    """The ADOPTED mark a raw page holds, or None (erased, torn, dirty suffix, invalid or RESETTING)."""
    mark, suffix = data[:protocol.OD_STORE_MARK_SIZE], data[protocol.OD_STORE_MARK_SIZE:]
    if suffix != b"\xff" * len(suffix):
        return None
    try:
        kind = decode_mark(mark)[0]
    except ValueError:
        return None
    return mark if kind == protocol.OD_STORE_MARK_ADOPTED else None


def current_mark(sector):
    for _, data in sorted(mark_pages(sector).items(), reverse=True):
        mark = page_mark(data)
        if mark is not None:
            return mark
    return None


def adopt_page(sector):
    used = [page for page, data in mark_pages(sector).items() if data != b"\xff" * len(data)]
    page = max(used, default=protocol.OD_STORE_MARK_PAGE_FIRST - 1) + 1
    return page if page <= protocol.OD_STORE_MARK_PAGE_LAST else None


def program_page(sector, page, data):
    offset = page * protocol.OD_STORE_MARK_PAGE_SIZE
    sector[offset:offset + len(data)] = data


def prefix_is_recognized(prefix):
    magic, version, count, zero, stride, _ = struct.unpack("<4sBBHII", prefix[:16])
    limit = {1: 32, 2: 240}.get(version)
    return (magic == b"IDIS" and limit is not None and 0 < count <= limit and zero == 0
            and stride and stride % 4096 == 0 and prefix[16:32] == bytes(16))


def raw_format_state(first, second):
    """INFO state from two independent reads of a raw format sector (13.1), before adoption."""
    if first is None or second is None or first[:32] != second[:32] or first[256:] != second[256:]:
        return "UNKNOWN"
    if first[32:256] != second[32:256]:
        return "UNKNOWN"
    if first == b"\xff" * 4096:
        return "BLANK"
    if first[:4] != b"IDIS":
        return "FOREIGN"
    if not prefix_is_recognized(first) or first[32:256] != b"\xff" * 224:
        return "INCOMPATIBLE"
    return "COMPATIBLE"


def nack_frame(code, sub):
    return bytes((protocol.RESP_NACK, protocol.RESP_STORE, code, sub))


def dictionary_values(fields):
    return tuple(packet(value) if isinstance(value, str) else value for value in fields)


def discover_store(minor, request, response):
    if minor < protocol.OD_STORE_PROTO_MINOR:
        return False
    name, fields = decode_request(request)
    return name == "LIST" and decode_reply(name, fields, response)[0] == "ack"


class TestStoreVectors(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.vectors = json.loads((HERE / "store_vectors.json").read_text(encoding="utf-8"))

    def test_golden_requests_and_replies(self):
        covered = set()
        for key, case in self.vectors["exchanges"].items():
            with self.subTest(key=key):
                request, reply = packet(case["request"]), packet(case["reply"])
                name, request_fields = decode_request(request)
                covered.add(name)
                self.assertEqual(subcode(name), case["subcommand"])
                self.assertEqual(request_fields, dictionary_values(case["request_fields"]))
                request_prefix = struct.pack(">HB", protocol.CMD_STORE, subcode(name))
                self.assertEqual(request, request_prefix + encoded_fields(
                    SUBCOMMANDS[name][0], case["request_fields"], name in VARIABLE_REQUESTS))
                reply_kind, reply_fields = decode_reply(name, request_fields, reply)
                self.assertEqual(reply_kind, "ack")
                self.assertEqual(reply_fields, dictionary_values(case["reply_fields"]))
                reply_prefix = bytes((protocol.RESP_ACK, protocol.RESP_STORE, subcode(name)))
                self.assertEqual(reply, reply_prefix + encoded_fields(
                    SUBCOMMANDS[name][1], case["reply_fields"], name in VARIABLE_REPLIES))
        self.assertEqual(covered, set(SUBCOMMANDS))

    def test_swift_store_flag_widths(self):
        mirror = (HERE.parent / "src" / "opendisplay_protocol.swift").read_text(encoding="utf-8")
        names = [name for name in vars(protocol) if name.startswith(("OD_STORE_CAP_", "OD_STORE_FLAG_"))]
        self.assertTrue(any(name.startswith("OD_STORE_CAP_") for name in names))
        self.assertTrue(any(name.startswith("OD_STORE_FLAG_") for name in names))
        for name in names:
            with self.subTest(name=name):
                self.assertRegex(mirror, rf"(?m)^public let {re.escape(name)}: UInt16\s*=")

    def test_slot_page_at_capacity_is_empty(self):
        exchanges = self.vectors["exchanges"]
        info = exchanges["available_info"]
        last_page = exchanges["slot_list"]
        at_capacity = exchanges["slot_list_end"]
        name, fields = decode_request(packet(info["request"]))
        _, store = decode_reply(name, fields, packet(info["reply"]))
        name, fields = decode_request(packet(last_page["request"]))
        _, page = decode_reply(name, fields, packet(last_page["reply"]))
        name, fields = decode_request(packet(at_capacity["request"]))
        _, terminal = decode_reply(name, fields, packet(at_capacity["reply"]))
        self.assertEqual(terminal[:2], page[:2])
        self.assertEqual(terminal[2], page[2] + page[3])
        self.assertEqual(terminal[2], store[5])
        self.assertEqual(terminal[3:], (0, b""))

    def test_malformed_and_unsupported_requests(self):
        for key, case in self.vectors["refusal_exchanges"].items():
            with self.subTest(key=key):
                request = packet(case["request"])
                with self.assertRaises(Rejection) as rejection:
                    decode_request(request)
                self.assertEqual(packet(case["reply"]),
                                 nack_frame(rejection.exception.code, request[2] if len(request) > 2 else 0))

    def test_reserved_fields_and_invalid_guard_combinations(self):
        cases = []
        for name in ("slot_detail", "write_direct", "display", "erase"):
            cases.extend((name, {2: slot}) for slot in (0xF0, 0xFF))
        cases.extend(("slot_list", {3: limit}) for limit in (0, 33))
        cases.extend(("initialize", {2: state}) for state in (0, 4, 5, 6, 7, 0xFF))
        cases.extend(("initialize", {3: options}) for options in (0x02, 0x03, 0x80, 0xFF))
        cases.extend((
            ("write_direct", {3: 3}),
            ("write_direct", {4: 1}),
            ("write_direct", {5: 1}),
            ("write_direct_exact", {5: 1}),
            ("write_direct", {3: 2}),
            ("write_pipe", {3: 2}),
            ("write_named_restart", {4: 1}),
            ("write_named", {3: 1}),
        ))
        for exchange, changes in cases:
            with self.subTest(exchange=exchange, changes=changes):
                case = self.vectors["exchanges"][exchange]
                name, _ = decode_request(packet(case["request"]))
                fields = list(case["request_fields"])
                for index, value in changes.items():
                    fields[index] = value
                body = encoded_fields(SUBCOMMANDS[name][0], fields, name in VARIABLE_REQUESTS)
                request = struct.pack(">HB", protocol.CMD_STORE, subcode(name)) + body
                with self.assertRaises(Rejection) as refusal:
                    decode_request(request)
                self.assertEqual(refusal.exception.code, error_code("MALFORMED"))

    def test_ambiguous_replies_cannot_be_application_acks(self):
        for key, (exchange, frame, expected) in self.vectors["classified_replies"].items():
            with self.subTest(key=key):
                request = packet(self.vectors["exchanges"][exchange]["request"])
                name, fields = decode_request(request)
                if frame is not None:
                    frame = packet(frame)
                if expected.startswith("invalid"):
                    with self.assertRaisesRegex(ValueError, expected[len("invalid"):].strip()):
                        decode_reply(name, fields, frame)
                else:
                    self.assertEqual(decode_reply(name, fields, frame)[0], expected)

    def test_discovery_requires_revision_and_valid_admitted_reply(self):
        case = self.vectors["exchanges"]["inventory_page"]
        request, ack = packet(case["request"]), packet(case["reply"])
        self.assertTrue(discover_store(14, request, ack))
        self.assertTrue(discover_store(14, request, packet(
            self.vectors["exchanges"]["empty_inventory"]["reply"])))
        self.assertFalse(discover_store(13, request, ack))
        self.assertFalse(discover_store(14, request, None))
        self.assertFalse(discover_store(14, request, b"\xff\x58"))
        self.assertFalse(discover_store(14, request, b"\x00\x58\xfe"))
        with self.assertRaises(ValueError):
            discover_store(14, request, ack[:-1])

    def test_authorization_and_continuity_refusals(self):
        exercised_codes = set()
        for key, (exchange, change, reply) in self.vectors["state_exchanges"].items():
            with self.subTest(key=key):
                request = packet(self.vectors["exchanges"][exchange]["request"])
                name, fields = decode_request(request)
                peer = replace(Peer(), **PEER_CHANGES[change])
                with self.assertRaises(Rejection) as rejection:
                    peer.admit(name, fields)
                code = rejection.exception.code
                exercised_codes.add(code)
                frame = packet(reply)
                self.assertEqual(frame, nack_frame(code, subcode(name)))
                self.assertEqual(decode_reply(name, fields, frame), ("refusal", code))
        self.assertEqual(exercised_codes, {error_code(reason) for reason in ERRORS[1:]})

    def test_display_temporary_availability_and_protected_erase(self):
        display = self.vectors["exchanges"]["display"]
        name, fields = decode_request(packet(display["request"]))
        for availability in range(3, 7):
            with self.subTest(availability=availability):
                peer = Peer(display_availability=availability)
                with self.assertRaises(Rejection) as refusal:
                    peer.admit(name, fields)
                self.assertEqual(refusal.exception.code, error_code("UNAVAILABLE"))
                replace(peer, display_availability=0).admit(name, fields)
        for availability in (1, 2, 7):
            with self.subTest(availability=availability):
                with self.assertRaises(Rejection) as refusal:
                    Peer(display_availability=availability).admit(name, fields)
                self.assertEqual(refusal.exception.code, error_code("CONFLICT"))

        erase = self.vectors["exchanges"]["erase"]
        for state in (0xF8, 0xFF):
            with self.subTest(state=state):
                frame = bytearray(packet(erase["request"]))
                frame[13:] = struct.pack("<BII", state, 0, 0)
                name, fields = decode_request(frame)
                peer = Peer(slot_state=state, digest=0, group=0)
                with self.assertRaises(Rejection) as refusal:
                    peer.admit(name, fields)
                self.assertEqual(refusal.exception.code, error_code("CONFLICT"))

    def test_recheck_after_queue_or_upload_admission(self):
        for exchange in ("write_direct", "display", "erase"):
            with self.subTest(exchange=exchange):
                case = self.vectors["exchanges"][exchange]
                name, fields = decode_request(packet(case["request"]))
                initial = Peer()
                initial.admit(name, fields)
                swapped = replace(initial, binding=packet("88 77 66 55 44 33 22 11"))
                self.assertEqual(swapped.digest, initial.digest)
                with self.assertRaises(Rejection) as rejection:
                    swapped.admit(name, fields)
                self.assertEqual(rejection.exception.code, error_code("STALE"))
                rebooted = replace(initial, binding=packet("B1 22 33 44 55 66 77 88"))
                with self.assertRaises(Rejection) as rejection:
                    rebooted.admit(name, fields)
                self.assertEqual(rejection.exception.code, error_code("STALE"))

    def test_adoption_requires_a_current_unadopted_binding(self):
        case = self.vectors["exchanges"]["adopt"]
        name, fields = decode_request(packet(case["request"]))
        existing = Peer(adopted=False)
        existing.admit(name, fields)
        kind, (store_id, new_binding) = decode_reply(name, fields, packet(case["reply"]))
        self.assertEqual((kind, store_id), ("ack", fields[0]))
        refreshed = replace(existing, adopted=True, binding=new_binding)
        with self.assertRaises(Rejection) as rejection:
            refreshed.admit(name, (store_id, new_binding))
        self.assertEqual(rejection.exception.code, error_code("CONFLICT"))
        with self.assertRaises(Rejection) as rejection:
            refreshed.admit(name, fields)
        self.assertEqual(rejection.exception.code, error_code("STALE"))

    def test_initialization_offer_is_bound_and_consumed(self):
        case = self.vectors["exchanges"]["initialize"]
        name, fields = decode_request(packet(case["request"]))
        blank = self.vectors["exchanges"]["blank_info"]
        info_name, info_request = decode_request(packet(blank["request"]))
        _, blank_info = decode_reply(info_name, info_request, packet(blank["reply"]))
        self.assertEqual(blank_info[3], protocol.OD_STORE_STATE_BLANK)
        self.assertTrue(blank_info[4] & protocol.OD_STORE_FLAG_INITIALIZE)
        self.assertFalse(blank_info[4] & protocol.OD_STORE_FLAG_ADOPTED)
        reference = (blank_info[0], blank_info[-1])
        self.assertEqual(fields, (*reference, blank_info[3], 0))
        vectors = self.vectors["initialization_refusals"]

        def offered(**changes):
            peer = Peer(**{"compatible_layout": False, "adopted": False, **changes})
            peer.info(reference, bool(blank_info[4] & protocol.OD_STORE_FLAG_INITIALIZE))
            return peer

        def refused(peer, attempt, key):
            with self.assertRaises(Rejection) as rejection:
                peer.admit(name, attempt)
            self.assertEqual(packet(vectors[key]), nack_frame(rejection.exception.code, subcode(name)))
            self.assertIsNone(peer.offer)

        wrong_state = (*reference, protocol.OD_STORE_STATE_FOREIGN, 0)
        changed_binding = packet("88 77 66 55 44 33 22 11")
        restore = {"busy": False, "io_failure": False, "reachable": True,
                   "same_initialization_evidence": True, "lock_continuity_lost": False,
                   "continuity_uncertain": False}
        for reason, changes, attempt, retry in (
            ("changed_medium", {"binding": changed_binding}, fields, "replay_stale"),
            ("known_stale_while_busy", {"binding": changed_binding, "busy": True}, fields, "replay_stale"),
            ("unavailable_continuity_proven", {"reachable": False}, fields, "replay"),
            ("unavailable_continuity_uncertain", {"reachable": False, "continuity_uncertain": True},
             fields, "replay_stale"),
            ("busy", {"busy": True}, fields, "replay"),
            ("lock_stale_while_busy", {"busy": True, "same_initialization_evidence": False},
             fields, "replay"),
            ("read_failure_continuity_proven", {"io_failure": True}, fields, "replay"),
            ("read_failure_continuity_lost", {"io_failure": True, "lock_continuity_lost": True},
             fields, "replay_stale"),
            ("changed_format_sector", {"same_initialization_evidence": False}, fields, "replay_stale"),
            ("wrong_expected_state", {}, wrong_state, "replay"),
        ):
            with self.subTest(reason=reason):
                peer = offered(**changes)
                refused(peer, attempt, reason)
                # R stays current only where the rule says so; the offer never survives.
                restored = replace(peer, **restore)
                refused(restored, fields, retry)

        with self.subTest(reason="different_session"):
            peer = offered()
            peer.reconnect(2, packet("A1 22 33 44 55 66 77 88"))
            refused(peer, (reference[0], peer.binding, *fields[2:]), "different_session")
        with self.subTest(reason="sleep"):
            peer = offered()
            peer.sleep()
            refused(peer, fields, "sleep")
        with self.subTest(reason="offer_replaced"):
            peer = offered()
            peer.info((2, packet("21 32 43 54 65 76 87 98")), True)
            refused(peer, fields, "offer_replaced")
        with self.subTest(reason="not_offered"):
            peer = offered()
            peer.info(reference, False)
            refused(peer, fields, "not_offered")
        with self.subTest(reason="info_refused"):
            peer = offered()
            peer.info()
            refused(peer, fields, "info_refused")
        with self.subTest(reason="current_adoption"):
            peer = Peer(compatible_layout=True, adopted=True)
            self.assertFalse(peer.info_from_state(reference[0]))
            self.assertIsNone(peer.offer)
            self.assertTrue(offered().info_from_state(reference[0]))
            # The adoption rule alone refuses, even with a matching state byte and offer.
            peer.offer = (peer.session, reference)
            refused(peer, fields, "current_adoption")

        peer = offered()
        malformed = packet(case["request"])[:-1]
        without_owner = replace(peer, owner=False)
        with self.assertRaises(Rejection) as rejected:
            without_owner.request(malformed)
        self.assertEqual(packet(vectors["auth_before_shape"]),
                         nack_frame(rejected.exception.code, subcode(name)))
        self.assertIsNotNone(without_owner.offer)
        with self.assertRaises(Rejection) as rejected:
            peer.request(malformed)
        self.assertEqual(packet(vectors["malformed"]), nack_frame(rejected.exception.code, subcode(name)))
        self.assertIsNone(peer.offer)
        with self.assertRaises(Rejection) as replay:
            peer.request(packet(case["request"]))
        self.assertEqual(packet(vectors["replay"]), nack_frame(replay.exception.code, subcode(name)))

        peer.info(reference, True)
        peer.request(packet(case["request"]))
        self.assertIsNone(peer.offer)
        _, (store_id, new_binding) = decode_reply(name, fields, packet(case["reply"]))
        initialized = self.vectors["exchanges"]["initialized_info"]
        info_name, info_request = decode_request(packet(initialized["request"]))
        _, info = decode_reply(info_name, info_request, packet(initialized["reply"]))
        self.assertEqual((info[0], info[-1]), (store_id, new_binding))
        self.assertEqual(info[3], protocol.OD_STORE_STATE_AVAILABLE)
        self.assertTrue(info[4] & protocol.OD_STORE_FLAG_ADOPTED)
        self.assertFalse(info[4] & protocol.OD_STORE_FLAG_INITIALIZE)
        peer = replace(peer, binding=new_binding, adopted=True, compatible_layout=True,
                       store_state=info[3])
        peer.info((store_id, new_binding), bool(info[4] & protocol.OD_STORE_FLAG_INITIALIZE))
        refused(peer, fields, "old_reference_after_success")

    def test_old_two_step_initialize_frames_are_refused(self):
        for key in ("initialize_nine_byte_body", "initialize_ten_byte_body",
                    "reserved_07_seventeen_byte_body"):
            with self.subTest(key=key):
                case = self.vectors["refusal_exchanges"][key]
                request = packet(case["request"])
                peer = Peer(compatible_layout=False, adopted=False)
                peer.info((request[3], request[4:12]), True)
                with self.assertRaises(Rejection) as rejection:
                    peer.request(request)
                self.assertEqual(packet(case["reply"]), nack_frame(rejection.exception.code, request[2]))
                if request[2] == subcode("INITIALIZE"):
                    self.assertIsNone(peer.offer)

    def test_scrub_option_uses_the_same_offer(self):
        """Every store that offers INITIALIZE accepts SCRUB; the option does not change admission."""
        for key in ("initialize", "initialize_scrub"):
            with self.subTest(key=key):
                case = self.vectors["exchanges"][key]
                name, fields = decode_request(packet(case["request"]))
                self.assertEqual(fields[3], case["request_fields"][3])
                peer = Peer(compatible_layout=False, adopted=False, store_state=fields[2])
                peer.info(fields[:2], True)
                peer.admit(name, fields)
                self.assertIsNone(peer.offer)
                self.assertEqual(decode_reply(name, fields, packet(case["reply"]))[0], "ack")
        sd = Peer(compatible_layout=False, adopted=False, sd_store=True)
        self.assertFalse(sd.info_from_state(7))
        for key in ("reserved_0c_subcommand", "reserved_0d_subcommand", "reserved_0e_subcommand"):
            with self.subTest(key=key):
                with self.assertRaises(Rejection) as rejection:
                    decode_request(packet(self.vectors["refusal_exchanges"][key]["request"]))
                self.assertEqual(rejection.exception.code, error_code("UNSUPPORTED"))

    def test_ownership_mark_encoding(self):
        marks = self.vectors["ownership_marks"]
        device = packet(marks["device"])
        raw, sd = marks["raw"], marks["sd"]
        raw_key = packet(raw["prefix"]) + struct.pack("<II", raw["start"], raw["length"])
        self.assertEqual(len(packet(raw["prefix"])), 32)
        self.assertEqual(zlib.crc32(raw_key), raw["bind"])
        self.assertEqual(zlib.crc32(struct.pack("<QI", sd["capacity"], sd["fat_serial"])), sd["bind"])
        self.assertEqual(struct.pack("<I", protocol.OD_STORE_MARK_MAGIC), b"ODOW")
        for key, case in marks["marks"].items():
            with self.subTest(key=key):
                medium = marks[case["medium"]]
                reset = packet(case.get("reset", "00 00 00 00 00 00 00 00"))
                encoded = encode_mark(case["kind"], device, packet(case["nonce"]),
                                      packet(medium["medium"]), medium["bind"], reset)
                self.assertEqual(encoded, packet(case["bytes"]))
                self.assertEqual(decode_mark(encoded),
                                 (case["kind"], device, packet(case["nonce"]),
                                  packet(medium["medium"]), medium["bind"], reset))

    def test_invalid_marks_are_rejected(self):
        good = packet(self.vectors["ownership_marks"]["marks"]["raw_adopted"]["bytes"])

        def resealed(offset, value):
            body = bytearray(good[:60])
            body[offset] = value
            return bytes(body) + struct.pack("<I", zlib.crc32(body))

        cases = {
            "short": good[:-1],
            "long": good + b"\xff",
            "crc": good[:-1] + bytes((good[-1] ^ 1,)),
            "magic": resealed(0, 0x50),
            "version": resealed(4, 2),
            "kind_zero": resealed(5, 0),
            "kind_unknown": resealed(5, 3),
            "reserved_6": resealed(6, 1),
            "reset_in_adopted": resealed(52, 1),
            "erased": b"\xff" * protocol.OD_STORE_MARK_SIZE,
        }
        zero_nonce = bytearray(good[:60])
        zero_nonce[24:32] = bytes(8)
        cases["zero_nonce"] = bytes(zero_nonce) + struct.pack("<I", zlib.crc32(zero_nonce))
        resetting = bytearray(packet(self.vectors["ownership_marks"]["marks"]["sd_resetting"]["bytes"])[:60])
        resetting[52:60] = bytes(8)
        cases["resetting_without_reset"] = bytes(resetting) + struct.pack("<I", zlib.crc32(resetting))
        for key, data in cases.items():
            with self.subTest(key=key):
                with self.assertRaises(ValueError):
                    decode_mark(data)

    def test_adoption_follows_the_live_medium(self):
        marks = self.vectors["ownership_marks"]
        device = packet(marks["device"])
        for key, live in (("raw_adopted", marks["raw"]), ("sd_adopted", marks["sd"])):
            mark = packet(marks["marks"][key]["bytes"])
            medium = packet(live["medium"])
            with self.subTest(key=key):
                self.assertTrue(mark_adopts(mark, device, medium, live["bind"]))
                self.assertFalse(mark_adopts(mark, bytes(16), medium, live["bind"]))
                self.assertFalse(mark_adopts(mark, device, bytes(16), live["bind"]))
                self.assertFalse(mark_adopts(mark, device, medium, live["bind"] ^ 1))
                self.assertFalse(mark_adopts(mark[:-1] + b"\x00", device, medium, live["bind"]))
        resetting = packet(marks["marks"]["sd_resetting"]["bytes"])
        self.assertFalse(mark_adopts(resetting, device, packet(marks["sd"]["medium"]), marks["sd"]["bind"]))

    def test_raw_mark_pages(self):
        marks = self.vectors["ownership_marks"]
        device = packet(marks["device"])
        raw = marks["raw"]
        medium = packet(raw["medium"])
        first = packet(marks["marks"]["raw_adopted"]["bytes"])
        second = encode_mark(protocol.OD_STORE_MARK_ADOPTED, device, packet("01 02 03 04 05 06 07 08"),
                             medium, raw["bind"])
        prefix = packet(raw["prefix"])
        sector = bytearray(b"\xff" * 4096)
        sector[:32] = prefix
        self.assertEqual(current_mark(sector), None)
        self.assertEqual(adopt_page(sector), protocol.OD_STORE_MARK_PAGE_FIRST)

        program_page(sector, 1, first)
        self.assertEqual(current_mark(sector), first)
        self.assertEqual(adopt_page(sector), 2)
        # A cut ADOPT leaves a torn page: it is skipped and never reused.
        program_page(sector, 2, second[:20])
        self.assertEqual(current_mark(sector), first)
        self.assertEqual(adopt_page(sector), 3)
        program_page(sector, 3, second)
        self.assertEqual(current_mark(sector), second)
        self.assertTrue(mark_adopts(current_mark(sector), device, medium, raw["bind"]))
        # An erased page below a used one is not reused.
        gap = bytearray(b"\xff" * 4096)
        program_page(gap, 4, first)
        self.assertEqual(adopt_page(gap), 5)
        full = bytearray(sector)
        program_page(full, protocol.OD_STORE_MARK_PAGE_LAST, second)
        self.assertIsNone(adopt_page(full))
        self.assertEqual(current_mark(full), second)
        # The mark pages never change the 32-byte prefix the format check reads.
        self.assertEqual(bytes(full[:32]), prefix)
        self.assertEqual(bytes(full[32:256]), b"\xff" * 224)

        # A dirty 192-byte suffix makes the page hold no mark; the page counts as used.
        dirty = bytearray(sector)
        program_page(dirty, 4, second + b"\x00")
        self.assertEqual(current_mark(dirty), second)
        self.assertEqual(adopt_page(dirty), 5)
        program_page(dirty, 5, first)
        dirty[5 * 256 + 200] = 0x7F
        self.assertEqual(current_mark(dirty), second)
        # A RESETTING mark in a raw page is ignored; the highest ADOPTED mark stays current.
        resetting = encode_mark(protocol.OD_STORE_MARK_RESETTING, device, packet("09 0A 0B 0C 0D 0E 0F 10"),
                                medium, raw["bind"], packet(marks["earlier_reset"]))
        ignored = bytearray(sector)
        program_page(ignored, 4, resetting)
        self.assertEqual(current_mark(ignored), second)
        self.assertEqual(adopt_page(ignored), 5)
        # A higher valid ADOPTED mark for another device is current and leaves the store unadopted.
        foreign = bytearray(sector)
        program_page(foreign, 4, encode_mark(protocol.OD_STORE_MARK_ADOPTED, bytes(16),
                                             packet("11 12 13 14 15 16 17 18"), medium, raw["bind"]))
        self.assertFalse(mark_adopts(current_mark(foreign), device, medium, raw["bind"]))
        # A complete mark that survived a cut before the ACK reads adopted.
        cut = bytearray(b"\xff" * 4096)
        cut[:32] = prefix
        program_page(cut, adopt_page(cut), second)
        self.assertTrue(mark_adopts(current_mark(cut), device, medium, raw["bind"]))

    def test_raw_format_sector_states(self):
        marks = self.vectors["ownership_marks"]
        prefix = packet(marks["raw"]["prefix"])
        mark = packet(marks["marks"]["raw_adopted"]["bytes"])

        def sector(head=b"", pages=()):
            data = bytearray(b"\xff" * 4096)
            data[:len(head)] = head
            for page, content in pages:
                program_page(data, page, content)
            return bytes(data)

        def resealed_prefix(offset, value):
            data = bytearray(prefix)
            data[offset] = value
            return bytes(data)

        compatible = sector(prefix, ((1, mark),))
        dirty_32 = bytearray(compatible)
        dirty_32[100] = 0
        cases = {
            "erased": (sector(), "BLANK"),
            "compatible_with_mark": (compatible, "COMPATIBLE"),
            "compatible_without_mark": (sector(prefix), "COMPATIBLE"),
            "compatible_torn_mark": (sector(prefix, ((1, mark[:20]),)), "COMPATIBLE"),
            "ff_prefix_dirty_mark_page": (sector(pages=((1, mark),)), "FOREIGN"),
            "ff_prefix_dirty_tail": (sector(b"\xff" * 32 + b"\x00"), "FOREIGN"),
            "ff_prefix_dirty_sector_end": (sector()[:4095] + b"\x00", "FOREIGN"),
            "zero_magic": (sector(b"\x00" * 4 + prefix[4:]), "FOREIGN"),
            "torn_magic": (sector(b"ID"), "FOREIGN"),
            "other_format": (sector(b"FAT32   "), "FOREIGN"),
            "version_ff": (sector(resealed_prefix(4, 0xFF)), "INCOMPATIBLE"),
            "unsupported_version": (sector(resealed_prefix(4, 3)), "INCOMPATIBLE"),
            "zero_count": (sector(resealed_prefix(5, 0)), "INCOMPATIBLE"),
            "dirty_reserved_prefix": (sector(resealed_prefix(20, 1)), "INCOMPATIBLE"),
            "dirty_32_255": (bytes(dirty_32), "INCOMPATIBLE"),
        }
        for key, (data, state) in cases.items():
            with self.subTest(key=key):
                self.assertEqual(raw_format_state(data, data), state)
        # Reads that fail or disagree, including disagreement confined to the mark pages, give UNKNOWN.
        torn = sector(prefix, ((1, mark[:20]),))
        self.assertEqual(raw_format_state(compatible, torn), "UNKNOWN")
        self.assertEqual(raw_format_state(compatible, None), "UNKNOWN")
        self.assertEqual(raw_format_state(sector(), sector(pages=((15, mark),))), "UNKNOWN")

    def test_card_mark_file(self):
        marks = self.vectors["ownership_marks"]
        device = packet(marks["device"])
        sd = marks["sd"]
        medium = packet(sd["medium"])
        mark = packet(marks["marks"]["sd_adopted"]["bytes"])
        # A complete mark that survived a cut before the ACK reads adopted; a torn or padded file does not.
        self.assertTrue(card_mark_adopts(mark, device, medium, sd["bind"]))
        self.assertFalse(card_mark_adopts(mark[:40], device, medium, sd["bind"]))
        self.assertFalse(card_mark_adopts(mark + b"\xff", device, medium, sd["bind"]))
        self.assertFalse(card_mark_adopts(b"", device, medium, sd["bind"]))

    def test_reset_resume_requires_the_current_reset(self):
        marks = self.vectors["ownership_marks"]
        device = packet(marks["device"])
        sd = marks["sd"]
        medium = packet(sd["medium"])
        case = marks["marks"]["sd_resetting"]
        current = packet(case["reset"])
        resetting = packet(case["bytes"])
        self.assertTrue(resume_touches_card(resetting, device, current, medium, sd["bind"]))
        earlier = packet(marks["earlier_reset"])
        self.assertFalse(resume_touches_card(resetting, device, earlier, medium, sd["bind"]))
        old_card = encode_mark(protocol.OD_STORE_MARK_RESETTING, device, packet(case["nonce"]), medium,
                               sd["bind"], earlier)
        self.assertFalse(resume_touches_card(old_card, device, current, medium, sd["bind"]))
        self.assertFalse(resume_touches_card(resetting, bytes(16), current, medium, sd["bind"]))
        self.assertFalse(resume_touches_card(resetting, device, current, bytes(16), sd["bind"]))
        self.assertFalse(resume_touches_card(resetting, device, current, medium, sd["bind"] ^ 1))
        self.assertFalse(resume_touches_card(resetting[:40], device, current, medium, sd["bind"]))
        adopted = packet(marks["marks"]["sd_adopted"]["bytes"])
        self.assertFalse(resume_touches_card(adopted, device, current, medium, sd["bind"]))
        # Outside a reset a RESETTING mark reads unadopted.
        self.assertFalse(card_mark_adopts(resetting, device, medium, sd["bind"]))

    def test_legacy_host_view_and_scope(self):
        legacy = self.vectors["legacy"]
        info = struct.pack(">H", protocol.CMD_FLASH_INFO)
        self.assertEqual(info, packet(legacy["info_request"]))
        listing = struct.pack(">H", protocol.CMD_FLASH_LIST)
        self.assertEqual(listing, packet(legacy["list_request"]))
        erase_all = struct.pack(">HB", protocol.CMD_FLASH_ERASE, protocol.FLASH_ERASE_ALL)
        self.assertEqual(erase_all, packet(legacy["erase_all_request"]))

        self.assertEqual(legacy_geometry(packet(legacy["raw_info"])), (1, 2, 4096, 8192, 0))
        raw_slots = legacy_slots(packet(legacy["raw_list"]), 0, 2)
        self.assertEqual(raw_slots, ((0, 0xFC, 0x10203040), (1, 0xFF, 0)))
        self.assertEqual(legacy_geometry(packet(legacy["absent_sd_info"])), (0, 0, 0, 0, 1))
        for name, echo in (("absent_sd_list", protocol.RESP_FLASH_LIST),
                           ("absent_sd_erase_all", protocol.RESP_FLASH_ERASE)):
            self.assertEqual(packet(legacy[name]), bytes((protocol.RESP_NACK, echo)))
        self.assertEqual(packet(legacy["raw_after_sd_erase_attempt"]), packet(legacy["raw_list"]))

        # On a reachable legacy store the 0xFF byte is the ACK's slot sentinel.
        # The same bytes cannot distinguish legacy decrypt refusal from success.
        self.assertEqual(packet(legacy["erase_all_ack"]), b"\x00\x49\xff")
        self.assertEqual(packet(legacy["legacy_decrypt_refusal"]), packet(legacy["erase_all_ack"]))
        self.assertEqual(legacy_slots(packet(legacy["verify_erase_list"]), 0, 2),
                         ((0, 0xFF, 0), (1, 0xFF, 0)))

    def test_downgrade_peer_keeps_legacy_slot_access(self):
        downgrade = self.vectors["downgrade"]
        ident = packet(downgrade["ident_reply"])
        self.assertEqual(ident[:2], bytes((protocol.RESP_ACK, protocol.RESP_READ_IDENT)))
        self.assertEqual(ident[2], 13)
        request = packet(self.vectors["exchanges"]["inventory_page"]["request"])
        probe_reply = packet(downgrade["admitted_store_probe_reply"])
        self.assertFalse(discover_store(ident[2], request, probe_reply))
        self.assertFalse(discover_store(protocol.OD_STORE_PROTO_MINOR, request, probe_reply))
        self.assertEqual(len(ident), 5 + 7 * ident[4])
        self.assertEqual(packet(downgrade["info_reply"]),
                         packet(self.vectors["legacy"]["raw_info"]))
        self.assertEqual(packet(downgrade["list_reply"]),
                         packet(self.vectors["legacy"]["raw_list"]))


if __name__ == "__main__":
    unittest.main()
