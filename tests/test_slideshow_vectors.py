#!/usr/bin/env python3
"""Check slideshow interoperability vectors with an independent fixture peer."""

from binascii import crc_hqx
import json
from pathlib import Path
import struct
import sys
import unittest


HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "src"))

import opendisplay_protocol as protocol
from opendisplay_structs import ActionEffect, ActionTrigger, ConfigPacketType


VECTORS = json.loads((HERE / "slideshow_vectors.json").read_text())
LEGACY, ORDERED = 0, 1
BINDINGS = 0xB6
QUALIFIED = 8
FLASH = 0x2B
ACTION = 0xB2
CONFIG_SIZES = {0x01: 22, 0x02: 22, 0x04: 30, 0x20: 46, FLASH: 32}
STORE = b"\x00\x58"
ZERO_TOKEN = bytes(8)


class Rejection(ValueError):
    pass


def require(condition, reason="MALFORMED"):
    if not condition:
        raise Rejection(reason)


def packet(hex_string):
    return bytes.fromhex(hex_string)


def ack(subcode, payload=b""):
    return bytes((protocol.RESP_ACK, STORE[1], subcode)) + payload


def nack(subcode, reason):
    error = getattr(protocol, "OD_ERR_STORE_" + str(reason))
    return bytes((protocol.RESP_NACK, STORE[1], error, subcode))


def decode_ident_minor(frame):
    require(len(frame) >= 5 and frame[:2] == bytes((protocol.RESP_ACK, protocol.CMD_READ_IDENT)))
    count = frame[4]
    records_end = 5 + 7 * count
    require(count <= 4 and len(frame) >= records_end)
    tail = frame[records_end:]
    if tail:
        require(len(tail) >= 6)
        if len(tail) > 6:
            board_len = tail[6]
            require(board_len <= protocol.OD_IDENT_BOARD_MAX and len(tail) >= 7 + board_len)
    return frame[2]


def decode_list_caps(frame, start, limit):
    require(len(frame) >= 7 and frame[:3] == ack(protocol.OD_STORE_LIST))
    flags, cursor, count = struct.unpack("<HBB", frame[3:7])
    ids = list(frame[7:])
    require(len(ids) == count <= limit and ids == sorted(set(ids)))
    require(all(start <= ident < 0xFF for ident in ids))
    require(cursor == protocol.OD_STORE_LIST_END or (ids and cursor == ids[-1] + 1))
    return flags


def decode_order(body):
    require(len(body) >= 2)
    mode, count, *ids = body
    require(len(ids) == count)
    require((mode == LEGACY and not ids) or (mode == ORDERED and 1 <= count <= protocol.OD_SLIDESHOW_SOURCE_MAX))
    require(0xFF not in ids and len(ids) == len(set(ids)))
    return mode, ids


def decode_info(frame):
    require(frame[:3] == ack(protocol.OD_STORE_SLIDESHOW_INFO))
    body = frame[3:]
    require(len(body) >= 3 and len(body) >= 3 + body[1])
    order_end = 2 + body[1]
    mode, ids = decode_order(body[:order_end])
    flags = body[order_end]
    require(not flags & ~3)
    rest = body[order_end + 1:]
    require(len(rest) == 10 * bool(flags & 1) + 18 * bool(flags & 2))
    references = []
    for bit in (1, 2):
        if not flags & bit:
            references.append(None)
            continue
        ident, token, slot = struct.unpack("<B8sB", rest[:10])
        require(ident != 0xFF and token != ZERO_TOKEN and slot < 240)
        reference = [ident, token.hex(), slot]
        rest = rest[10:]
        if bit == 2:
            reference.extend(struct.unpack("<II", rest))
        references.append(reference)
    return [mode, ids, *references]


def config_blob(records):
    body = bytes((1,)) + b"".join(records)
    crc = crc_hqx(bytes(2) + body, 0xFFFF)
    return struct.pack("<H", len(body) + 4) + body + struct.pack("<H", crc)


def config_packets(frame):
    require(len(frame) >= 5 and frame[2] == 1)
    require(crc_hqx(bytes(2) + frame[2:-2], 0xFFFF) == int.from_bytes(frame[-2:], "little"))
    rest = frame[3:-2]
    while rest:
        require(len(rest) >= 2)
        number, ident = rest[:2]
        if ident >= 0x80:
            require(len(rest) >= 4)
            start = 4
            size = int.from_bytes(rest[2:4], "little")
        else:
            require(ident in CONFIG_SIZES)
            start = 2
            size = CONFIG_SIZES[ident]
        end = start + size
        require(len(rest) >= end)
        yield number, ident, rest[start:end], rest[:end]
        rest = rest[end:]


def decode_bindings(records, descriptors, sd_supported=True):
    matching = [(number, body) for number, ident, body, _ in records if ident == BINDINGS]
    if not matching:
        return []
    require(len(matching) == 1)
    _, body = matching[0]
    require(len(body) >= 2)
    version, count, *ids = body
    require(version == 0 and count == len(ids) and 1 <= count <= 2)
    require(0xFF not in ids and count == len(set(ids)))
    require(all(ident in descriptors for ident in ids), "UNKNOWN_STORE")
    selected = [descriptors[ident] for ident in ids]
    backends = [backend for backend, _ in selected]
    legacy_sd = legacy_config(records)[0] == "sd"
    require(sd_supported or not (legacy_sd or "sd" in backends), "UNSUPPORTED")
    require(backends.count("nor") <= 1 and backends.count("sd") + legacy_sd <= 1, "CONFLICT")
    require(len({region for _, region in selected}) == len(selected), "CONFLICT")
    return ids


def wired(pin):
    return pin not in (0, 255)


def legacy_config(records, *, stop_on_unknown=False):
    """Model legacy storage selection and pins with only fixture FlashConfig records."""
    nor = []
    sd = []
    for _, ident, body, _ in records:
        if stop_on_unknown and ident == BINDINGS:
            break
        if ident != FLASH:
            continue
        if body[1] == 0 and body[3] & 1:
            nor.append(body)
        if (body[1] == 1 and not body[3] & 1 and body[11] == 0
                and all(wired(body[index]) for index in (4, 5, 6, 12))
                and (not wired(body[7]) or body[8] <= 1)):
            sd.append(body)
    chosen_sd = min(sd, default=None)
    chosen_nor = min(nor, default=None)
    return ["sd" if chosen_sd else "nor", chosen_sd.hex() if chosen_sd else None,
            chosen_nor.hex() if chosen_nor else None]


def next_candidate(order, sizes, cursor, glass, state, *, busy=False):
    if busy:
        return None, 0
    positions = [(ident, slot) for ident in order for slot in range(sizes[ident])]
    start = (positions.index(cursor) + 1) % len(positions) if cursor in positions else 0
    for visited, candidate in enumerate(positions[start:] + positions[:start], 1):
        verdict = state.get(candidate, "eligible")
        if verdict == "unsafe":
            return None, visited
        if candidate != glass and verdict == "eligible":
            return candidate, visited
    return None, len(positions)


def shuffle_rank(order, eligible, rank):
    """Map a single sampled rank to the selected store's local candidate."""
    for ident in order:
        candidates = eligible[ident]
        if rank < len(candidates):
            return ident, candidates[rank]
        rank -= len(candidates)
    raise ValueError("rank outside the eligible population")


def shuffle_step(order, eligible, played, glass, ranks, skip, queue_accepts):
    remaining = {ident: set(eligible[ident]) for ident in order}
    if glass is not None:
        remaining[glass[0]].discard(glass[1])
    attempts = []
    for rank in ranks:
        candidates = {ident: sorted(slot for slot in remaining[ident] if (ident, slot) not in played)
                      for ident in order}
        rollover = not any(candidates.values())
        if rollover:
            candidates = {ident: sorted(remaining[ident]) for ident in order}
        population = sum(map(len, candidates.values()))
        if not population:
            break
        candidate = shuffle_rank(order, candidates, rank)
        attempts.append([population, list(candidate)])
        if candidate in skip:
            remaining[candidate[0]].remove(candidate[1])
            continue
        if queue_accepts:
            return attempts, candidate, (set() if rollover else played) | {candidate}
        break
    return attempts, None, played


def prev_candidate(history, current, incarnations, refusal):
    """Find the newest eligible entry with a matching durable incarnation."""
    for index in range(len(history) - 1, -1, -1):
        reference = history[index]
        ident, incarnation, _ = reference
        if incarnations.get(ident) == incarnation and reference != current and reference not in refusal:
            return reference, history[:index]
    return None, history


def convert_navigation(case):
    """Mode changes carry only proven, qualified identities across the boundary."""
    legacy = case["legacy_id"]
    incarnation = case["current_incarnation"]

    def convert(reference, *, glass=False):
        if reference is None:
            return None
        ident, captured, slot = reference[:3]
        if ident != legacy or incarnation is None or captured != incarnation:
            return None
        if "ordered_sources" not in case:
            return [slot, *reference[3:]] if glass else slot
        if not glass and ident not in case["ordered_sources"]:
            return None
        return reference

    before = case["before"]
    history = [converted for value in before["history"] if (converted := convert(value)) is not None]
    return {"cursor": convert(before["cursor"]), "history": history,
            "glass": convert(before["glass"], glass=True), "round": []}


def accept_explicit(case):
    """Apply the navigation effect of queue acceptance and eventual successful draw."""
    cursor = case["before"]["cursor"]
    history = case["before"]["history"].copy()
    glass = case["before"]["glass"]
    played = case["before"]["round"]
    if not case.get("accepted", True):
        return case["before"]
    target = case["target"]
    qualified = target[1] is not None
    legacy_target = case["mode"] == LEGACY and target[0] == case["legacy_id"]
    ordered_target = case["mode"] == ORDERED and qualified
    if legacy_target or ordered_target:
        if cursor is not None and cursor != target:
            history.append(cursor)
        cursor = target
    elif case["mode"] == ORDERED:
        cursor = None
        glass = None
    if case.get("refresh_started", True):
        glass = None
    if case.get("draw_completed", False) and qualified:
        glass = target + case["fingerprint"]
    return {"cursor": cursor, "history": history, "glass": glass, "round": played}


def encode_current_identity(reference, incarnations, session_bindings):
    if reference is None:
        return b""
    ident, incarnation, slot, *fingerprint = reference
    binding = session_bindings.get(ident)
    if not binding or incarnations.get(ident) != incarnation:
        return b""
    wire = struct.pack("<B8sB", ident, packet(binding), slot)
    return wire + (struct.pack("<II", *fingerprint) if fingerprint else b"")


class FixturePeer:
    def __init__(self, case):
        self.order = [LEGACY, []]
        self.configured = set(case["stores"])
        self.feature = case.get("supported", True)
        self.owner = case.get("owner", True)
        self.capacity = case.get("capacity", 8)
        self.busy = case.get("busy", False)
        self.reply_fits = case.get("reply_fits", True)
        self.saved = case.get("saved", True)
        self.commits = 0

    def configure(self, frame):
        subcode = protocol.OD_STORE_SLIDESHOW_CONFIG
        try:
            require(frame[:3] == STORE + bytes((subcode,)))
            require(self.owner, "FORBIDDEN")
            mode, ids = decode_order(frame[3:])
            require(self.feature, "UNSUPPORTED")
            require(set(ids) <= self.configured, "UNKNOWN_STORE")
            require(len(ids) <= self.capacity, "CAPACITY")
            require(not self.busy, "BUSY")
            require(self.reply_fits, "MTU")
            if self.order != [mode, ids]:
                require(self.saved, "IO")
                self.order = [mode, ids]
                self.commits += 1
            return ack(subcode, frame[3:])
        except Rejection as error:
            return nack(subcode, error)


class SlideshowVectorsTest(unittest.TestCase):
    def test_capability_negotiation(self):
        case = VECTORS["capabilities"]
        self.assertEqual(protocol.CMD_STORE.to_bytes(2, "big"), STORE)
        list_request = packet(case["list_request"])
        self.assertEqual(list_request, STORE + bytes((protocol.OD_STORE_LIST, 0, 8)))
        start, limit = list_request[3:]
        self.assertEqual([protocol.OD_STORE_SLIDESHOW_INFO, protocol.OD_STORE_SLIDESHOW_CONFIG],
                         [0x0F, 0x10])
        masks = [getattr(protocol, name) for name in case["names"]]
        for caps in case["peers"]:
            with self.subTest(caps["name"]):
                minor = decode_ident_minor(packet(caps["ident"]))
                flags = decode_list_caps(packet(caps["reply"]), start, limit)
                version_allows = minor >= protocol.OD_SLIDESHOW_PROTO_MINOR
                self.assertEqual([version_allows and bool(flags & mask) for mask in masks], caps["supported"])
        for caps in case["malformed"]:
            with self.subTest(caps["name"]), self.assertRaises(Rejection):
                decode_ident_minor(packet(caps["ident"]))
                decode_list_caps(packet(caps["reply"]), start, limit)

    def test_status_frames(self):
        self.assertEqual(packet(VECTORS["info_request"]), STORE + bytes((protocol.OD_STORE_SLIDESHOW_INFO,)))
        for case in VECTORS["info_replies"]:
            with self.subTest(case["name"]):
                self.assertEqual(decode_info(packet(case["reply"])), case["status"])
        for case in VECTORS["invalid_info_replies"]:
            with self.subTest(case["name"]), self.assertRaises(Rejection):
                decode_info(packet(case["reply"]))

    def test_config_frames(self):
        for case in VECTORS["selection"]:
            with self.subTest(case["name"]):
                peer = FixturePeer(case)
                for exchange in case["exchanges"]:
                    request = packet(exchange["request"])
                    self.assertEqual(peer.configure(request), packet(exchange["reply"]))
                    self.assertEqual(peer.order, exchange["order"])
                    self.assertEqual(peer.commits, exchange["commits"])

    def test_storage_bindings_and_old_config_round_trip(self):
        self.assertEqual(int(ConfigPacketType.OD_PKT_FLASH), FLASH)
        self.assertEqual(int(getattr(ConfigPacketType, VECTORS["binding_packet_name"])), BINDINGS)
        descriptors = {int(ident): data for ident, data in VECTORS["descriptors"].items()}
        for case in VECTORS["legacy_configs"]:
            with self.subTest(case["name"]):
                baseline = packet(case["baseline"])
                candidate = packet(case["extended"])
                records = list(config_packets(candidate))
                for frame, old_rewrite_retains_unknown in ((baseline, False), (candidate, True)):
                    before = list(config_packets(frame))
                    after = config_blob([raw for _, ident, _, raw in before
                                         if old_rewrite_retains_unknown or ident != BINDINGS])
                    self.assertEqual(after, frame)
                    self.assertEqual(legacy_config(config_packets(after)), case["legacy_selection"])
                old_records = [raw for _, ident, _, raw in records if ident != BINDINGS]
                self.assertEqual(config_blob(old_records), baseline)
                self.assertEqual(decode_bindings(records, descriptors), case["bindings"])
                self.assertEqual(legacy_config(records), legacy_config(config_packets(baseline)))
                self.assertEqual(legacy_config(records, stop_on_unknown=True), case["legacy_selection"])
        checked_failure = packet(VECTORS["invalid_bindings_commit_reply"])
        self.assertEqual(checked_failure, bytes((protocol.RESP_NACK, protocol.CMD_CONFIG_CHUNK,
                                                 protocol.OD_ERR_CONFIG_WRITE_FAILED, 0)))
        for case in VECTORS["invalid_bindings"]:
            with self.subTest(case["name"]), self.assertRaisesRegex(Rejection, case["fixture_reason"]):
                upstream = (packet(VECTORS["legacy_configs"][1]["baseline"])[3:-2]
                            if case.get("legacy_sd") else b"")
                frame = config_blob([upstream, *(packet(raw) for raw in case["packets"])])
                decode_bindings(list(config_packets(frame)), descriptors, case.get("sd_supported", True))

    def test_action_addressing(self):
        self.assertEqual(int(ConfigPacketType.OD_PKT_ACTION_TABLE), ACTION)
        self.assertEqual(int(getattr(ActionEffect, VECTORS["action_effect_name"])), QUALIFIED)
        for case in VECTORS["actions"]:
            with self.subTest(case["name"]):
                number, ident, body, _ = next(config_packets(config_blob([packet(case["tlv"])])))
                self.assertEqual((number, ident), (0, ACTION))
                size, trigger, trigger_arg, flags, count = struct.unpack("<BBHBB", body[:6])
                self.assertEqual((size, trigger, trigger_arg, flags),
                                 (len(body), ActionTrigger.OD_ACTION_TRIG_HOST, 0x42, 1))
                self.assertEqual(len(body), 6 + 4 * count)
                new_choices, old_choices = [], []
                for effect, arg0, arg1, _ in struct.iter_unpack("<BBBB", body[6:]):
                    if effect == ActionEffect.OD_ACTION_EFF_DISPLAY_SLOT:
                        old_choices.append([case["legacy_id"], arg0])
                        new_choices.append([case["legacy_id"], arg0])
                    elif (effect == QUALIFIED and arg0 in case["available"]
                          and arg0 != 0xFF and arg1 < 240):
                        new_choices.append([arg0, arg1])
                self.assertEqual(new_choices, case["new_choices"])
                self.assertEqual(old_choices, case["old_choices"])

    def test_next_for_one_full_367_image_round(self):
        case = VECTORS["next_367"]
        order = case["order"]
        sizes = dict(zip(order, case["slots"]))
        cursor = None
        selected = []
        for _ in range(case["total"]):
            cursor, attempts = next_candidate(order, sizes, cursor, cursor, {})
            self.assertEqual(attempts, 1)
            selected.append(cursor)
        self.assertEqual(len(set(selected)), 367)
        self.assertEqual(selected, [(ident, slot) for ident in order for slot in range(sizes[ident])])
        for step, expected in case["checkpoints"]:
            self.assertEqual(list(selected[step - 1]), expected)
        self.assertEqual(next_candidate(order, sizes, cursor, cursor, {})[0], tuple(case["wrap"]))

    def test_next_absence_and_failure(self):
        for case in VECTORS["next_edges"]:
            with self.subTest(case["name"]):
                order = case["order"]
                sizes = dict(zip(order, case["slots"]))
                for ident in case.get("absent", []):
                    sizes[ident] = 0
                state = {}
                for ident, count in case.get("skip_prefixes", []):
                    state.update({(ident, slot): "skip" for slot in range(count)})
                state.update({tuple(ref): "skip" for ref in case.get("skip", [])})
                state.update({tuple(ref): "unsafe" for ref in case.get("unsafe", [])})
                cursor = case.get("cursor")
                glass = case.get("glass")
                candidate, attempts = next_candidate(order, sizes, tuple(cursor) if cursor else None,
                                                     tuple(glass) if glass else None, state,
                                                     busy=case.get("busy", False))
                self.assertEqual([list(candidate) if candidate else None, attempts], case["result"])

    def test_shuffle_ranks(self):
        for case in VECTORS["shuffle"]:
            with self.subTest(case["name"]):
                order = case["order"]
                eligible = {ident: list(range(count)) for ident, count in zip(order, case["eligible"])}
                picks = [shuffle_rank(order, eligible, rank) for rank in range(sum(case["eligible"]))]
                self.assertEqual(len(set(picks)), sum(case["eligible"]))
                for rank, expected in case["checkpoints"]:
                    self.assertEqual(list(picks[rank]), expected)
                with self.assertRaises(ValueError):
                    shuffle_rank(order, eligible, len(picks))

    def test_shuffle_tentative_round(self):
        for case in VECTORS["shuffle_rounds"]:
            with self.subTest(case["name"]):
                order = case["order"]
                eligible = {ident: slots for ident, slots in zip(order, case["eligible"])}
                played = set(map(tuple, case["played"]))
                glass = case.get("glass")
                skip = set(map(tuple, case.get("skip", [])))
                attempts, accepted, next_round = shuffle_step(order, eligible, played, glass, case["ranks"],
                                                               skip, case.get("queue_accepts", True))
                self.assertEqual(attempts, case["attempts"])
                self.assertEqual(list(accepted) if accepted else None, case["accepted"])
                self.assertEqual(sorted(map(list, next_round)), case["next_round"])

    def test_unscoped_erase_all_keeps_other_source_playable(self):
        case = VECTORS["legacy_erase"]
        order = case["order"]
        legacy_id = case["legacy_id"]
        image_sets = {int(ident): set(slots) for ident, slots in case["images"].items()}
        request = packet(case["request"])
        self.assertEqual(request, struct.pack(">HB", protocol.CMD_FLASH_ERASE, 0xFF))
        image_sets[legacy_id].clear()
        self.assertEqual(packet(case["list_reply"]), bytes((protocol.RESP_ACK, protocol.CMD_FLASH_LIST,
                                                            len(image_sets[legacy_id]))))
        self.assertEqual(image_sets, {int(ident): set(slots) for ident, slots in case["remaining"].items()})
        sizes = dict(zip(order, case["slots"]))
        state = {(ident, slot): "skip" for ident in order for slot in range(sizes[ident])
                 if slot not in image_sets[ident]}
        candidate, _ = next_candidate(order, sizes, None, None, state)
        self.assertEqual(list(candidate), case["next"])

    def test_legacy_and_ordered_navigation_transitions(self):
        for case in VECTORS["mode_transitions"]:
            with self.subTest(case["name"]):
                self.assertEqual(convert_navigation(case), case["after"])
        for case in VECTORS["explicit_navigation"]:
            with self.subTest(case["name"]):
                self.assertEqual(accept_explicit(case), case["after"])

    def test_status_uses_current_connection_binding_for_durable_identity(self):
        case = VECTORS["status_binding"]
        mode, order = case["order"]
        subcode = protocol.OD_STORE_SLIDESHOW_INFO
        for event in case["events"]:
            with self.subTest(event["name"]):
                incarnations = {int(ident): v for ident, v in event["current_incarnations"].items()}
                session = {int(ident): v for ident, v in event["store_info_bindings"].items()}
                cursor = encode_current_identity(case["cursor"], incarnations, session)
                glass = encode_current_identity(case["glass"], incarnations, session)
                flags = int(bool(cursor)) | (int(bool(glass)) << 1)
                response = ack(subcode, bytes((mode, len(order), *order, flags)) + cursor + glass)
                self.assertEqual(response, packet(event["reply"]))
                self.assertEqual(decode_info(response)[2:] != [None, None], bool(flags))

    def test_prev_across_media(self):
        for case in VECTORS["prev"]:
            with self.subTest(case["name"]):
                history = list(map(tuple, case["history"]))
                current = tuple(case["cursor"])
                incarnations = {int(ident): incarnation for ident, incarnation in case["current_incarnations"].items()}
                refusal = set(map(tuple, case.get("refusal", [])))
                chosen, remaining = prev_candidate(history, current, incarnations, refusal)
                if not case.get("queued", True):
                    chosen, remaining = None, history
                self.assertEqual(list(chosen) if chosen else None, case["selected"])
                self.assertEqual(list(map(list, remaining)), case["remaining"])


if __name__ == "__main__":
    unittest.main()
