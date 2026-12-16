#!/usr/bin/env python3
"""Recompute public BLE claim fixtures. Variable-time arithmetic for tests only."""

import hashlib
import hmac
import json
from pathlib import Path
import re
import struct
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "src"))

import opendisplay_protocol as protocol
import opendisplay_structs as wire


# P-256 and the two distinct points in RFC 9382 section 6.
P = 0xffffffff00000001000000000000000000000000ffffffffffffffffffffffff
Q = 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551
B = 0x5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b
G = (0x6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296,
     0x4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5)


def curve(x):
    return (x**3 - 3*x + B) % P


def constant(x, parity):
    y = pow(curve(x), (P + 1)//4, P)
    return x, y if y % 2 == parity else P-y


M = constant(0x886e2f97ace46e55ba9dd7242579f2993b64e16ef3dcab95afd497333d8fa12f, 0)
N = constant(0xd8bbd6c639c62937b04d997f38c3770719c629d7014d49a24b4f98baa1292b49, 1)


def add(a, b):
    if a is None:
        return b
    if b is None:
        return a
    x, y = a
    u, v = b
    if x == u and (y+v) % P == 0:
        return None
    num, den = (3*x*x-3, 2*y) if x == u else (v-y, u-x)
    slope = num * pow(den, -1, P) % P
    z = (slope*slope-x-u) % P
    return z, (slope*(x-z)-y) % P


def multiply(k, point):
    result = None
    for bit in bin(k)[2:]:
        result = add(result, result)
        if bit == "1":
            result = add(result, point)
    return result


def be(n):
    return n.to_bytes(32, "big")


def encode(point):
    x, y = point
    return b"\x04" + be(x) + be(y)


def unmask(data, own, mask):
    if len(data) != 65 or data[0] != 4 or data == own:
        raise ValueError("invalid share")
    x, y = int.from_bytes(data[1:33], "big"), int.from_bytes(data[33:], "big")
    if x >= P or y >= P or y*y % P != curve(x):
        raise ValueError("invalid point")
    point = add((x, y), (mask[0], -mask[1] % P))
    if point is None:
        raise ValueError("identity")
    return point


def fields(*args):
    return b"".join(struct.pack("<Q", len(a)) + a for a in args)


def sha(data):
    return hashlib.sha256(data).digest()


def mac(key, data):
    return hmac.digest(key, data, "sha256")


def kdf(key, info, size):
    prk = mac(bytes(32), key)
    block = mac(prk, info + b"\x01")
    if size > 32:
        block += mac(prk, block + info + b"\x02")
    return block[:size]


def exchange(ia, ib, w, x, y):
    if not all(0 < n < Q for n in (w, x, y)):
        raise ValueError("invalid scalar")
    wm, wn = multiply(w, M), multiply(w, N)
    pa = encode(add(multiply(x, G), wm))
    pb = encode(add(multiply(y, G), wn))
    ka = multiply(x, unmask(pb, pa, wn))
    kb = multiply(y, unmask(pa, pb, wm))
    if ka != kb:
        raise ValueError("peers disagree")
    tt = fields(ia, ib, pa, pb, encode(ka), be(w))
    digest = sha(tt)
    return {"w": be(w), "x": be(x), "y": be(y), "pA": pa, "pB": pb,
            "K": encode(ka), "TT": tt, "HASH(TT)": digest,
            "Ke": digest[:16], "Ka": digest[16:]}


def confirm(exchange, aad):
    keys = kdf(exchange["Ka"], b"ConfirmationKeys" + aad, 32)
    return {"KcA": keys[:16], "KcB": keys[16:],
            "cA": mac(keys[:16], exchange["TT"]), "cB": mac(keys[16:], exchange["TT"])}


def context(inputs, result):
    uid = bytes.fromhex(inputs["uid"])
    return [b"OD/claim/1/create-owner", b"OD/host", b"OD/display" + uid,
            b"\x02", b"\x01", b"\x01", uid, struct.pack("<I", inputs["T"]),
            bytes.fromhex(inputs["H"]), bytes.fromhex(inputs["D"]),
            struct.pack("<H", inputs["draw_ms"]), struct.pack("<I", inputs["remaining_ms"]),
            struct.pack("<H", inputs["S"]), bytes([inputs["a"]]), result["pA"], result["pB"]]


def project(inputs):
    uid, nonce = bytes.fromhex(inputs["uid"]), bytes.fromhex(inputs["D"])
    wide = kdf(inputs["digits"].encode("ascii"), b"OD/claim/1/password" + uid + nonce, 40)
    result = exchange(b"OD/host", b"OD/display" + uid, int.from_bytes(wide, "big") % Q,
                      int(inputs["x"], 16), int(inputs["y"], 16))
    parts = context(inputs, result)
    t, h, d = parts[7:10]
    s, a = parts[12:14]
    c = fields(*parts)
    aad = sha(c)
    result.update(confirm(result, aad))
    j = sha(fields(aad, result["cA"], result["cB"]))
    owner = kdf(result["Ke"], b"OD/claim/1/owner" + j, 16)
    kc = kdf(result["Ke"], b"OD/claim/1/commit" + j, 32)
    kr = kdf(result["Ke"], b"OD/claim/1/receipt" + j, 32)
    commit = fields(b"OD/claim/1/A-to-B", j, t, s, a, b"\x01")
    u = mac(kc, commit)
    receipt = fields(b"OD/claim/1/B-to-A", j, t, s, a, u, b"\x01")
    result.update(wide=wide, transaction=t+h+d, C=c, AAD=aad, J=j, owner=owner,
                  kc=kc, kr=kr, commit_input=commit, U=u, receipt_input=receipt,
                  V=mac(kr, receipt))
    return result


def hex_map(values):
    return {name: value.hex() for name, value in values.items()}


def frames(kind, t, s, payload):
    chunks = [payload[i:i+10] for i in range(0, len(payload), 10)] or [b""]
    return [(struct.pack("<2sBBIH", b"\x00\x59", kind, i | (128 if i+1 == len(chunks) else 0),
                         t, s) + chunk).hex() for i, chunk in enumerate(chunks)]


class ClaimVectors(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = json.loads((HERE / "ble_claim_vectors.json").read_text())
        cls.cases = json.loads((HERE / "ble_claim_credentials.json").read_text())

    def test_revision(self):
        self.assertEqual((protocol.OD_PROTOCOL_VERSION_MAJOR, protocol.OD_PROTOCOL_VERSION_MINOR,
                          protocol.OD_IDENT_PROTO_MINOR_MAX), (3, 0, 10))
        self.assertEqual(protocol.OD_SLIDESHOW_PROTO_MINOR, 10)
        self.assertEqual(protocol.OD_STANDARD_PROTO_MINOR, 9)
        self.assertEqual((protocol.OD_SEC2_VERSION, protocol.OD_SEC2_STATUS_LEN), (2, 19))
        self.assertEqual((protocol.OD_SEC_ERR_ACCEPT_PENDING, protocol.OD_SEC_ERR_UNSUPPORTED),
                         (0x10, 0x11))
        self.assertEqual([k for k, v in vars(protocol).items() if k.startswith("CMD_") and v == 89],
                         ["CMD_BLE_CLAIM"])

    def test_rfc9382_appendix_b(self):
        vector = self.data["rfc9382"]
        result = exchange(b"server", b"client", *(int(vector[k], 16) for k in ("w", "x", "y")))
        result.update(confirm(result, b""))
        self.assertEqual(hex_map(result), vector)

    def test_attempts(self):
        self.assertEqual([v["input"]["a"] for v in self.data["success"]], [1, 2, 3])
        for vector in self.data["success"]:
            inputs = vector["input"]
            self.assertRegex(inputs["digits"], r"^0[0-9]{5}$")
            result = project(inputs)
            self.assertEqual(hex_map(result), vector["expected"])
            parts = context(inputs, result)
            for i, case in enumerate(self.data["altered_context"]):
                changed = parts.copy()
                changed[i] = bytes([parts[i][0] ^ 1]) + parts[i][1:]
                proof = confirm(result, sha(fields(*changed)))
                for name in ("cA", "cB"):
                    self.assertNotEqual(proof[name], result[name], case)
            self.assertNotEqual(result["U"], mac(result["kc"], result["commit_input"][:-1]+b"\x02"))
            self.assertNotEqual(result["V"], mac(result["kr"], result["receipt_input"][:-1]+b"\x02"))

    def test_invalid_scalars(self):
        for n in (0, Q, Q+1):
            with self.assertRaisesRegex(ValueError, "invalid scalar"):
                exchange(b"server", b"client", n, 1, 1)

    def test_points(self):
        first = self.data["success"][0]["expected"]
        for case in self.data["invalid_shares"]:
            if "reduced" in case:
                raw = bytes.fromhex(case["bytes"])
                x = int.from_bytes(raw[1:33], "big")
                y = int.from_bytes(raw[33:], "big")
                self.assertTrue(x >= P or y >= P)
                self.assertEqual(encode((x % P, y % P)).hex(), case["reduced"])
                self.assertEqual(curve(x % P), y*y % P)
            with self.subTest(case=case["name"]), self.assertRaisesRegex(ValueError, case["reject"]):
                unmask(bytes.fromhex(case["bytes"]), bytes.fromhex(first["pB"]),
                       multiply(int(first["w"], 16), M))

    def test_wire(self):
        self.assertEqual(wire.BleClaimHeader.SIZE, protocol.OD_BLE_CLAIM_HEADER_LEN)
        self.assertEqual(protocol.OD_BLE_CLAIM_PAYLOAD_MAX + wire.BleClaimHeader.SIZE, 76)
        self.assertEqual(len(self.data["wire"]), 20)
        for name, sample in self.data["wire"].items():
            symbol = re.sub(r"(?<!^)([A-Z])", r"_\1", name).upper()
            kind = getattr(protocol, "OD_BLE_CLAIM_KIND_" + symbol)
            payload = bytes.fromhex(sample["payload"])
            self.assertEqual(len(payload), getattr(protocol, "OD_BLE_CLAIM_" + symbol + "_LEN"))
            self.assertLessEqual(len(payload) + wire.BleClaimHeader.SIZE, 82)
            if payload:
                model = getattr(wire, "BleClaim" + name)
                self.assertEqual(model.unpack(payload).pack(), payload)
            self.assertEqual(frames(kind, sample["T"], sample["S"], payload), sample["frames"])
            for frame in sample["frames"]:
                self.assertLessEqual(len(bytes.fromhex(frame)), 20)
                header = wire.BleClaimHeader.unpack(bytes.fromhex(frame)[:10])
                self.assertEqual((header.transaction, header.submission), (sample["T"], sample["S"]))

    def test_wire_transcript(self):
        sample = self.data["success"][0]
        inputs, expected = sample["input"], sample["expected"]
        prefix = bytes([protocol.OD_BLE_CLAIM_VERSION, protocol.OD_BLE_CLAIM_SUITE])
        attempt = bytes([inputs["a"]])
        payloads = {
            "Discover": prefix,
            "Status": prefix + bytes.fromhex(inputs["uid"]) + bytes(4),
            "Start": prefix + bytes.fromhex(inputs["H"]),
            "Accepted": struct.pack("<H", inputs["draw_ms"]),
            "Ready": bytes.fromhex(inputs["D"]) + struct.pack("<I", inputs["remaining_ms"]),
            "ShareA": bytes.fromhex(expected["pA"]),
            "ShareB": attempt + bytes.fromhex(expected["pB"]),
            "ConfirmA": bytes.fromhex(expected["cA"]),
            "ConfirmB": attempt + bytes.fromhex(expected["cB"]),
            "Commit": attempt + bytes([protocol.OD_BLE_CLAIM_ACTION_INSTALL]) + bytes.fromhex(expected["U"]),
            "Receipt": attempt + bytes([protocol.OD_BLE_CLAIM_OUTCOME_DURABLE]) + bytes.fromhex(expected["V"]),
        }
        for name, payload in payloads.items():
            message = self.data["wire"][name]
            self.assertEqual(payload.hex(), message["payload"], name)
            self.assertEqual(message["T"], inputs["T"] - int(name in ("Discover", "Status")))
            submission = name.startswith(("Share", "Confirm")) or name in ("Commit", "Receipt")
            self.assertEqual(message["S"], inputs["S"] if submission else 0)

    def test_legacy(self):
        for request, refusal in self.data["legacy"].items():
            data = bytes.fromhex(request)
            self.assertEqual(data[:2], protocol.CMD_SEC_CLAIM.to_bytes(2, "big"))
            self.assertEqual(bytes.fromhex(refusal), bytes([
                0xff, data[1], data[2] if len(data) > 2 else 0, protocol.OD_SEC_ERR_UNSUPPORTED]))

    def test_zero_serial(self):
        case = self.data["zero_serial"]
        request = bytes.fromhex(case["request"])
        header = wire.BleClaimHeader.unpack(request[:10])
        self.assertEqual(header.transaction, 0)
        self.assertEqual(header.kind, protocol.OD_BLE_CLAIM_KIND_DISCOVER)
        self.assertEqual(request[10:], bytes.fromhex(self.data["wire"]["Discover"]["payload"]))
        refusal = bytes([header.kind, protocol.OD_BLE_CLAIM_ERROR_MALFORMED])
        self.assertEqual(frames(protocol.OD_BLE_CLAIM_KIND_REJECTED, header.transaction,
                                header.submission, refusal), [case["rejected"]])

    def test_deadlines(self):
        remaining = self.data["success"][0]["input"]["remaining_ms"]
        limits = [
            lambda t: t < 120000, lambda t: t < remaining - 2000,
            lambda t: t < 5000, lambda t: t <= 8000,
            lambda t: t < 15000, lambda t: t <= 2000, lambda t: t <= 8000,
        ]
        self.assertEqual(len(self.data["deadlines_ms"]), len(limits))
        for (phase, limit, boundary), timely in zip(self.data["deadlines_ms"], limits):
            self.assertIn(boundary, ("inclusive", "exclusive"))
            self.assertTrue(timely(limit-1), phase)
            self.assertEqual(timely(limit), boundary == "inclusive", phase)
            self.assertFalse(timely(limit+1), phase)

    def test_host_wait_during_slow_send(self):
        case = self.data["host_wait_ms"]
        send = case["Tsend"]
        for now, expected in case["wait"]:
            elapsed = now - send
            phase = "storage" if elapsed < 5000 else "recovery" if elapsed < 10000 else "unconfirmed"
            self.assertEqual(phase, expected, now)
        self.assertGreater(case["send_complete"], send + 10000)
        first = max(send + 1000, case["send_complete"])
        self.assertEqual(case["pending_polls"], list(range(first, case["click"] + 30000, 1000)))

    def test_corrections(self):
        # Near-expiry submissions and the full transit allowances on both retries.
        timing = self.data["corrections"]
        device = timing["completion"] + 120000
        host = timing["first_ready"] + self.data["success"][0]["input"]["remaining_ms"] - 2000
        for step in timing["mismatches"]:
            self.assertLess(step["click"], host)
            self.assertLess(step["arrival"], device)
            self.assertLessEqual(step["arrival"] - step["click"], 1000)
            self.assertLessEqual(step["handoff"] - step["click"], 8000)
            self.assertLessEqual(step["editable"] - step["handoff"], 1000)
            self.assertLessEqual(step["editable"] - step["received"], 250)
            device = max(device, step["handoff"] + 32000)
            host = max(host, step["editable"] + 30000)
            self.assertEqual([host, device], step["expiry"])
        self.assertEqual(timing["third_click"] + 1, host)
        self.assertLess(timing["third_click"] + 1000, device)

    def test_fragment_replay(self):
        sample = self.data["wire"]["ShareA"]
        for case in self.data["replay"]:
            chunks = []
            result = "partial"
            for frame in case["frames"]:
                packet = bytes.fromhex(frame)
                header = wire.BleClaimHeader.unpack(packet[:10])
                self.assertEqual(header.prefix, protocol.CMD_BLE_CLAIM.to_bytes(2, "big"))
                self.assertEqual(header.kind, protocol.OD_BLE_CLAIM_KIND_SHARE_A)
                if header.transaction != sample["T"]:
                    self.assertEqual(header.transaction, case["retired_T"])
                    self.assertLess(header.transaction, sample["T"])
                    continue
                if header.submission < sample["S"]:
                    continue
                index = header.fragment & protocol.OD_BLE_CLAIM_FRAG_INDEX_MASK
                last = bool(header.fragment & protocol.OD_BLE_CLAIM_FRAG_LAST)
                if index < len(chunks) and chunks[index] == packet:
                    continue
                remaining = wire.BleClaimShareA.SIZE - index * protocol.OD_BLE_CLAIM_CHUNK_MAX
                expected = min(remaining, protocol.OD_BLE_CLAIM_CHUNK_MAX)
                if (header.submission != sample["S"] or index != len(chunks)
                        or len(packet) - wire.BleClaimHeader.SIZE != expected
                        or last != (remaining <= protocol.OD_BLE_CLAIM_CHUNK_MAX)):
                    result = "End 03"
                    break
                chunks.append(packet)
                if last:
                    result = "complete"
                    break
            self.assertEqual([result, len(chunks)], case["expect"], case["name"])

    def test_credentials(self):
        records = self.cases["records"]
        for record in records.values():
            for key, size in (("uid", 8), ("transaction", 28), ("owner", 16)):
                self.assertEqual(len(bytes.fromhex(record[key])), size)
        self.assertEqual(records["A"]["uid"], records["B"]["uid"])
        self.assertNotEqual(records["A"]["uid"], records["C"]["uid"])
        for key in ("transaction", "owner"):
            self.assertEqual(len({r[key] for r in records.values()}), 3)
        for case in self.cases["cases"]:
            self.assertTrue(case["steps"] and case["expect"], case["id"])


if __name__ == "__main__":
    unittest.main()
