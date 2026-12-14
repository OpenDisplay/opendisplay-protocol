#!/usr/bin/env python3
"""Check store wire vectors with an independent, fixture-only codec and peer."""

from dataclasses import dataclass, replace
import json
from pathlib import Path
import re
import struct
import sys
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
    "INITIALIZE": (REF + "B", REF),
    "WRITE_START": (REF + "BBII2s", REF + "B2s"),
    "DISPLAY": (REF + "BII", REF + "B"),
    "ERASE": (REF + "BBII", REF + "B"),
    "ERASE_ALL": (REF, REF),
    "RESET_REPORT": ("<HB", "<QBHB"),
    "RESET_RETRY": ("<QH", "<QH"),
    "RETIRE": ("<QH", "<QH"),
}
VARIABLE_REQUESTS = {"WRITE_START"}
VARIABLE_REPLIES = {"LIST", "SLOT_LIST", "WRITE_START", "RESET_REPORT"}
REFERENCE_REQUESTS = {
    "SLOT_LIST", "SLOT_DETAIL", "ADOPT", "INITIALIZE",
    "WRITE_START", "DISPLAY", "ERASE", "ERASE_ALL",
}
OWNER_ONLY = {
    "ADOPT", "INITIALIZE", "WRITE_START",
    "DISPLAY", "ERASE", "ERASE_ALL", "RESET_REPORT", "RESET_RETRY", "RETIRE",
}
IMAGE_OPERATIONS = {"WRITE_START", "DISPLAY", "ERASE", "ERASE_ALL"}
RECOVERY_CAPABILITIES = {
    "RESET_REPORT": protocol.OD_STORE_CAP_RESET_REPORT,
    "RESET_RETRY": protocol.OD_STORE_CAP_RESET_RETRY,
    "RETIRE": protocol.OD_STORE_CAP_RETIRE,
}
ERRORS = (
    "MALFORMED", "UNSUPPORTED", "UNKNOWN_STORE", "UNAVAILABLE", "STALE",
    "FORBIDDEN", "BUSY", "CONFLICT", "CAPACITY", "IO", "RECOVERY", "CONFIRMATION", "MTU",
)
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
        if name in ("LIST", "SLOT_LIST", "RESET_REPORT"):
            limit = fields[3] if name == "SLOT_LIST" else fields[1]
            require(1 <= limit <= protocol.OD_STORE_PAGE_MAX, "invalid page limit")
        if name == "RESET_REPORT":
            require(fields[0] != protocol.OD_STORE_REPORT_END, "reserved report start")
        if name in ("RESET_RETRY", "RETIRE"):
            require(fields[0] and fields[1] != protocol.OD_STORE_REPORT_END, "invalid report entry")
        if name in ("SLOT_DETAIL", "WRITE_START", "DISPLAY", "ERASE"):
            require(fields[2] < 240, "reserved slot index")
        if name == "WRITE_START":
            validate_start(fields)
        if name == "INITIALIZE":
            require(fields[2] in INITIALIZABLE_STATES, "invalid expected state")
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
        capabilities, cursor, count, ids = fields
        recovery_controls = protocol.OD_STORE_CAP_RESET_RETRY | protocol.OD_STORE_CAP_RETIRE
        require(not capabilities & recovery_controls or capabilities & protocol.OD_STORE_CAP_RESET_REPORT,
                "reset controls require reporting")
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
        if state in (protocol.OD_STORE_STATE_ABSENT, protocol.OD_STORE_STATE_UNKNOWN,
                     protocol.OD_STORE_STATE_QUARANTINED):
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
    elif name == "RESET_REPORT":
        start, limit = request
        epoch, flags, cursor, count, records = fields
        require(len(records) == 3 * count and count <= limit, "wrong reset report record count")
        require(cursor == 0xFFFF or (count and cursor == start + count), "wrong report cursor")
        if epoch == 0 or (start == 0 and not count):
            require(not (epoch or flags or count) and cursor == 0xFFFF, "invalid empty report")
    elif name in ("RESET_RETRY", "RETIRE"):
        require(fields == request, "wrong recovery operation echo")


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
    quarantined: bool = False
    adopted: bool = True
    busy: bool = False
    io_failure: bool = False
    can_persist: bool = True
    session: int = 1
    offer: Optional[Tuple[int, Tuple[int, bytes]]] = None
    recovery_confirmation: Optional[Tuple[int, str, int, int]] = None
    same_initialization_evidence: bool = True
    compatible_layout: bool = True
    sd_store: bool = False
    store_state: int = protocol.OD_STORE_STATE_BLANK
    continuity_uncertain: bool = False
    lock_continuity_lost: bool = False
    new_recovery_under_lock: bool = False
    invalidated: bool = False
    recovery_capabilities: int = (protocol.OD_STORE_CAP_RESET_REPORT | protocol.OD_STORE_CAP_RESET_RETRY
                                  | protocol.OD_STORE_CAP_RETIRE)
    proven_recovery_target: bool = True
    retirement_medium_present: bool = False
    report_outcomes: Tuple[int, ...] = (protocol.OD_STORE_RESET_ABSENT,
                                        protocol.OD_STORE_RESET_VERIFIED,
                                        protocol.OD_STORE_RESET_ABSENT)
    mtu: int = 256
    binding: bytes = packet("11 22 33 44 55 66 77 88")
    digest: int = 0x10203040
    group: int = 0x507090A0
    slot_count: int = 240
    slot_state: int = 0xFC
    display_availability: int = 0
    writable_empty_slot: bool = True
    matching_sd_reservation: bool = True
    epoch: int = 0x0102030405060708

    def reconnect(self, session, binding):
        self.session = session
        self.binding = binding
        self.offer = None
        self.recovery_confirmation = None

    def info(self, reference=None, initialize=False):
        """Every gated INFO clears the offer; only an ACK with INITIALIZE set grants a new one.
        A refused INFO is reference=None."""
        self.offer = (self.session, reference) if reference is not None and initialize else None

    def info_from_state(self, store_id):
        """INFO sets INITIALIZE only for a reachable, unquarantined raw store in an
        initializable state that is not a current adoption."""
        initialize = (self.reachable and not self.quarantined and not self.sd_store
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
        if name in RECOVERY_CAPABILITIES and not self.recovery_capabilities & RECOVERY_CAPABILITIES[name]:
            raise Rejection("UNSUPPORTED")
        if name in ("RESET_RETRY", "RETIRE"):
            if fields[0] != self.epoch:
                raise Rejection("STALE")
            entry = fields[1]
            if entry >= len(self.report_outcomes):
                raise Rejection("CONFLICT")
            outcome = self.report_outcomes[entry]
            settled = (protocol.OD_STORE_RESET_VERIFIED, protocol.OD_STORE_RESET_VERIFIED_AFTER_INCOMPLETE,
                       protocol.OD_STORE_RESET_RETIRED_UNSANITIZED)
            if outcome in settled:
                raise Rejection("CONFLICT")
            if self.recovery_confirmation != (self.session, name, *fields):
                raise Rejection("CONFIRMATION")
            self.recovery_confirmation = None
            if self.busy:
                raise Rejection("BUSY")
            if not self.proven_recovery_target:
                raise Rejection("RECOVERY")
            if name == "RETIRE" and self.retirement_medium_present:
                raise Rejection("CONFLICT")
        if not self.configured and name == "INFO":
            raise Rejection("UNKNOWN_STORE")
        if name not in REFERENCE_REQUESTS:
            return
        offer = self.take_offer() if name == "INITIALIZE" else None
        if not self.configured:
            raise Rejection("STALE")
        if fields[1] != self.binding or self.invalidated:
            raise Rejection("STALE")
        if self.quarantined:
            raise Rejection("RECOVERY")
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
            if self.new_recovery_under_lock or not self.same_initialization_evidence:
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
            if not self.can_persist:
                raise Rejection("CAPACITY")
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
    "stale_and_quarantined": {"quarantined": True, "binding": packet("A1 22 33 44 55 66 77 88")},
    "new_session": {"binding": packet("A1 22 33 44 55 66 77 88")},
    "new_incarnation": {"binding": packet("11 22 33 44 C5 66 77 88")},
    "unadopted": {"adopted": False},
    "changed_slot": {"digest": 0x10203041},
    "non_owner": {"owner": False},
    "unclaimed": {"owner": False},
    "full": {"can_persist": False, "adopted": False},
    "adopted": {"adopted": True},
    "changed_slot_state": {"slot_state": 0xF8},
    "changed_group": {"group": 0x507090A1},
    "occupied": {"writable_empty_slot": False},
    "changed_ordinary_slot": {"digest": 0x10203041, "group": 0},
    "not_sd_reservation": {"binding": packet("21 32 43 54 65 76 87 98"),
                           "matching_sd_reservation": False},
    "quarantined": {"quarantined": True},
    "no_offer": {"offer": None, "compatible_layout": False},
    "sd_initialize": {"sd_store": True, "compatible_layout": False},
    "changed_format_sector": {"same_initialization_evidence": False, "compatible_layout": False},
    "compatible_layout": {"compatible_layout": True},
    "no_recovery_operations": {"recovery_capabilities": 0},
    "display_identification_pending": {"display_availability": 5},
    "busy_reset": {"busy": True,
                   "recovery_confirmation": (1, "RESET_RETRY", 0x0102030405060708, 0)},
    "changed_epoch": {"epoch": 0x0102030405060709},
    "retire_current_epoch": {"epoch": 0x0102030405060709},
    "unproven_bounds": {"proven_recovery_target": False,
                        "recovery_confirmation": (1, "RESET_RETRY", 0x0102030405060708, 0)},
    "busy": {"busy": True, "adopted": False},
    "read_error": {"io_failure": True},
    "small_mtu": {"mtu": 49},
    "one_slot": {"slot_count": 1},
    "one_busy_slot": {"slot_count": 1, "busy": True},
    "no_report_entries": {"report_outcomes": ()},
    "verified_entry": {"report_outcomes": (protocol.OD_STORE_RESET_VERIFIED,)},
    "present_for_retirement": {"epoch": 0x0102030405060709, "retirement_medium_present": True,
                               "recovery_confirmation": (1, "RETIRE", 0x0102030405060709, 2)},
    "report_missing_retirement_entry": {"epoch": 0x0102030405060709, "report_outcomes": ()},
}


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
        for name, limit_field in (("slot_list", 3), ("reset_report", 1)):
            cases.extend((name, {limit_field: limit}) for limit in (0, 33))
        for name in ("reset_retry", "retire"):
            cases.extend(((name, {0: 0}), (name, {1: 0xFFFF})))
        cases.extend(("initialize", {2: state}) for state in (0, 4, 5, 6, 7, 0xFF))
        cases.extend((
            ("reset_report", {0: 0xFFFF}),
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

    def test_authorization_continuity_and_recovery_refusals(self):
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
        self.assertEqual(fields, (*reference, blank_info[3]))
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

        wrong_state = (*reference, protocol.OD_STORE_STATE_FOREIGN)
        changed_binding = packet("88 77 66 55 44 33 22 11")
        restore = {"busy": False, "io_failure": False, "can_persist": True, "reachable": True,
                   "quarantined": False, "same_initialization_evidence": True,
                   "lock_continuity_lost": False, "new_recovery_under_lock": False,
                   "continuity_uncertain": False}
        for reason, changes, attempt, retry in (
            ("changed_medium", {"binding": changed_binding}, fields, "replay_stale"),
            ("known_stale_while_busy", {"binding": changed_binding, "busy": True}, fields, "replay_stale"),
            ("known_recovery", {"quarantined": True}, fields, "replay"),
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
            ("new_recovery_evidence", {"new_recovery_under_lock": True}, fields, "replay_stale"),
            ("wrong_expected_state", {}, wrong_state, "replay"),
            ("capacity", {"can_persist": False}, fields, "replay"),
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
            refused(peer, (reference[0], peer.binding, fields[2]), "different_session")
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
        for key in ("initialize_nine_byte_body", "reserved_07_seventeen_byte_body"):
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

    def test_recovery_confirmation_cannot_be_reused_or_redirected(self):
        case = self.vectors["exchanges"]["reset_retry"]
        name, fields = decode_request(packet(case["request"]))
        vectors = self.vectors["recovery_confirmation_refusals"]
        without_confirmation = Peer(proven_recovery_target=False)
        with self.assertRaises(Rejection) as unconfirmed:
            without_confirmation.admit(name, fields)
        self.assertEqual(packet(vectors["proof_requires_confirmation"]),
                         nack_frame(unconfirmed.exception.code, subcode(name)))
        peer = Peer(recovery_confirmation=(1, name, *fields), proven_recovery_target=False)
        with self.assertRaises(Rejection) as failed:
            peer.admit(name, fields)
        self.assertEqual(packet(vectors["unproven_bounds"]),
                         nack_frame(failed.exception.code, subcode(name)))
        with self.assertRaises(Rejection) as replay:
            replace(peer, proven_recovery_target=True).admit(name, fields)
        self.assertEqual(packet(vectors["replay"]), nack_frame(replay.exception.code, subcode(name)))

        peer = Peer(recovery_confirmation=(1, name, *fields))
        with self.assertRaises(Rejection) as redirected:
            peer.admit("RETIRE", fields)
        self.assertEqual(packet(vectors["redirected"]),
                         nack_frame(redirected.exception.code, subcode("RETIRE")))
        self.assertEqual(peer.recovery_confirmation, (1, name, *fields))

        with self.assertRaises(Rejection) as stale:
            peer.admit(name, (fields[0] - 1, fields[1]))
        self.assertEqual(packet(vectors["stale_before_valid"]),
                         nack_frame(stale.exception.code, subcode(name)))
        self.assertEqual(peer.recovery_confirmation, (1, name, *fields))
        with self.assertRaises(Rejection) as ineligible:
            peer.admit(name, (fields[0], len(peer.report_outcomes)))
        self.assertEqual(packet(vectors["ineligible_before_valid"]),
                         nack_frame(ineligible.exception.code, subcode(name)))
        self.assertEqual(peer.recovery_confirmation, (1, name, *fields))
        peer.admit(name, fields)
        self.assertEqual(decode_reply(name, fields, packet(case["reply"])), ("ack", fields))
        with self.assertRaises(Rejection) as stale:
            replace(peer, epoch=peer.epoch + 1).admit(name, fields)
        self.assertEqual(packet(vectors["published_result"]),
                         nack_frame(stale.exception.code, subcode(name)))

        peer = Peer(recovery_confirmation=(1, name, *fields), busy=True)
        with self.assertRaises(Rejection) as busy:
            peer.admit(name, fields)
        self.assertEqual(packet(vectors["busy"]), nack_frame(busy.exception.code, subcode(name)))
        self.assertIsNone(peer.recovery_confirmation)
        with self.assertRaises(Rejection) as replay:
            replace(peer, busy=False).admit(name, fields)
        self.assertEqual(packet(vectors["replay"]), nack_frame(replay.exception.code, subcode(name)))

    def test_reset_results_persist_across_reclaim(self):
        first = self.vectors["exchanges"]["reset_report"]
        tail = self.vectors["exchanges"]["reset_report_tail"]
        name, first_request = decode_request(packet(first["request"]))
        _, tail_request = decode_request(packet(tail["request"]))
        owner = Peer()
        owner.admit(name, first_request)
        credentials_cleared = replace(owner, owner=False)
        with self.assertRaises(Rejection):
            credentials_cleared.admit(name, first_request)
        reclaimed = replace(credentials_cleared, owner=True)
        reclaimed.admit(name, first_request)
        reclaimed.admit(name, tail_request)
        _, (first_epoch, first_flags, cursor, count, records) = decode_reply(
            name, first_request, packet(first["reply"]))
        _, (tail_epoch, tail_flags, tail_cursor, tail_count, tail_records) = decode_reply(
            name, tail_request, packet(tail["reply"]))
        self.assertEqual(first_epoch, tail_epoch)
        self.assertEqual(tail_epoch, reclaimed.epoch)
        self.assertEqual(cursor, tail_request[0])
        self.assertEqual(tail_cursor, 0xFFFF)
        self.assertEqual((first_flags, tail_flags), (1, 1))
        self.assertEqual(count + tail_count, 3)
        self.assertEqual(tuple(struct.iter_unpack("<BBB", records + tail_records)),
                         ((2, 2, 2), (7, 1, 0), (254, 1, 2)))
        retry = self.vectors["exchanges"]["reset_retry"]
        retry_name, retry_fields = decode_request(packet(retry["request"]))
        self.assertEqual(retry_fields, (first_epoch, 0))
        retry_peer = replace(reclaimed, recovery_confirmation=(reclaimed.session, retry_name, *retry_fields))
        retry_peer.admit(retry_name, retry_fields)
        self.assertEqual(decode_reply(retry_name, retry_fields, packet(retry["reply"])),
                         ("ack", retry_fields))
        retried = self.vectors["exchanges"]["reset_report_after_retry"]
        _, retried_request = decode_request(packet(retried["request"]))
        _, (new_epoch, flags, _, _, records) = decode_reply(
            name, retried_request, packet(retried["reply"]))
        self.assertNotEqual(new_epoch, first_epoch)
        self.assertEqual(flags, protocol.OD_STORE_REPORT_INCOMPLETE)
        outcomes = [outcome for _, _, outcome in struct.iter_unpack("<BBB", records)]
        self.assertEqual(outcomes, [protocol.OD_STORE_RESET_VERIFIED_AFTER_INCOMPLETE,
                                    protocol.OD_STORE_RESET_VERIFIED,
                                    protocol.OD_STORE_RESET_ABSENT])

        retire = self.vectors["exchanges"]["retire"]
        retire_name, retire_fields = decode_request(packet(retire["request"]))
        self.assertEqual(retire_fields, (new_epoch, 2))
        retire_peer = replace(reclaimed, epoch=new_epoch,
                              recovery_confirmation=(reclaimed.session, retire_name, *retire_fields))
        retire_peer.admit(retire_name, retire_fields)
        self.assertEqual(decode_reply(retire_name, retire_fields, packet(retire["reply"])),
                         ("ack", retire_fields))
        retired = self.vectors["exchanges"]["reset_report_after_retire"]
        _, retired_request = decode_request(packet(retired["request"]))
        _, (final_epoch, final_flags, _, _, records) = decode_reply(
            name, retired_request, packet(retired["reply"]))
        self.assertNotIn(final_epoch, (first_epoch, new_epoch))
        self.assertEqual(final_flags, protocol.OD_STORE_REPORT_INCOMPLETE)
        outcomes[retire_fields[1]] = protocol.OD_STORE_RESET_RETIRED_UNSANITIZED
        self.assertEqual([outcome for _, _, outcome in struct.iter_unpack("<BBB", records)], outcomes)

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
