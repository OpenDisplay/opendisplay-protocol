#!/usr/bin/env python3
"""Recompute public BLE claim fixtures. Variable-time arithmetic for tests only."""

import hashlib
import hmac
import json
from pathlib import Path
import subprocess
import struct
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "src"))

import opendisplay_protocol as protocol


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


def hex_map(values):
    return {name: value.hex() for name, value in values.items()}


def frame(kind, body, command=protocol.CMD_BLE_CLAIM_V2):
    return struct.pack(">HBB", command, kind, protocol.OD_SEC2_WHOLE_VALUE) + body


def flip(data):
    return bytes([data[0] ^ 1]) + data[1:]


def cmac(key, message):
    # Public test data only. Use OpenSSL's AES-CMAC independently of the fixture generator.
    return subprocess.check_output(["openssl", "mac", "-binary", "-macopt", "cipher:AES-128-CBC",
                                    "-macopt", "hexkey:" + key.hex(), "CMAC"], input=message)


def derive(key, label, transcript):
    return cmac(key, b"\x01" + label + b"\x00" + transcript + b"\x00\x80")


def session(inputs, uid, key, install):
    dc, dd, Nc, Nd = (bytes.fromhex(inputs[name]) for name in ("dc", "dd", "Nc", "Nd"))
    c, d = int.from_bytes(dc, "big"), int.from_bytes(dd, "big")
    pc, pd = multiply(c, G), multiply(d, G)
    Qc, Qd = encode(pc)[1:], encode(pd)[1:]
    Z = be(multiply(c, pd)[0])
    if Z != be(multiply(d, pc)[0]):
        raise ValueError("ECDH mismatch")
    flags = protocol.OD_SEC2_DFLAG_HAS_PANEL | protocol.OD_SEC2_DFLAG_HAS_RESET_PIN
    if install:
        flags |= protocol.OD_SEC2_DFLAG_INSTALL
    Ta = b"OD2/auth" + bytes([protocol.OD_SEC2_VERSION, flags]) + uid + Qc + Qd + Nc + Nd
    ext = derive(key, b"OD2/k-ext", uid)
    prk = cmac(ext, Z)
    result = dict(dc=dc, dd=dd, Qc=Qc, Qd=Qd, Nc=Nc, Nd=Nd, Z=Z, Ta=Ta, K_ext=ext, PRK=prk)
    for field, label in (("tag_c", b"auth-c"), ("tag_d", b"auth-d"),
                         ("h2d", b"h2d"), ("d2h", b"d2h"), ("sid", b"sid")):
        result[field] = derive(prk, b"OD2/" + label, Ta)
    hello, finish = protocol.OD_SEC2_AUTH_HELLO, protocol.OD_SEC2_AUTH_FINISH
    cmd = protocol.CMD_SEC_AUTH
    result.update(hello=frame(hello, bytes([2, 86]) + Qc + Nc, cmd),
                  hello_reply=frame(hello, bytes([flags]) + Qd + Nd, cmd),
                  finish=frame(finish, result["tag_c"], cmd),
                  finish_reply=frame(finish, result["tag_d"] + struct.pack("<H", 3600), cmd))
    return result


def confirmations(ka, tt, aad):
    keys = kdf(ka, b"OD/claim/2/ConfirmationKeys" + aad, 32)
    return dict(KcA=keys[:16], KcB=keys[16:], cA=mac(keys[:16], tt), cB=mac(keys[16:], tt))


def project(inputs, i, wrong):
    uid, h, d = (bytes.fromhex(inputs[k]) for k in ("uid", "H", "D"))
    r = struct.pack("<I", inputs["remaining_ms"])
    ia, ib = b"OD/claim/2/host", b"OD/claim/2/display" + uid
    x, y = (int(inputs[k][i-1], 16) for k in ("x", "y"))
    host, display = inputs["wrong_digits"] if wrong else inputs["digits"], inputs["digits"]
    wide = [kdf(code.encode("ascii"), b"OD/claim/2/password" + uid + d, 40)
            for code in (host, display)]
    wa, wb = [int.from_bytes(value, "big") % Q for value in wide]
    if not all(0 < n < Q for n in (x, y, wa, wb)):
        raise ValueError("invalid scalar")
    b = encode(add(multiply(y, G), multiply(wb, N)))
    a = encode(add(multiply(x, G), multiply(wa, M)))
    parts = [b"OD/claim/2/create-owner", ia, ib, bytes([protocol.OD_SEC2_VERSION]),
             bytes([protocol.OD_BLE_CLAIM_VERSION]), bytes([protocol.OD_BLE_CLAIM_SUITE]),
             uid, h, d, r, bytes([i]), a, b]
    context = fields(*parts)
    aad = sha(context)
    result = dict(x=be(x), y=be(y), A=a, B=b, C=context, AAD=aad)
    peers = []
    for w, scalar, incoming, own, mask, seed in ((wa, x, b, a, N, wide[0]), (wb, y, a, b, M, wide[1])):
        k = encode(multiply(scalar, unmask(incoming, own, multiply(w, mask))))
        tt = fields(ia, ib, a, b, k, be(w))
        digest = sha(tt)
        peers.append(dict(wide=seed, w=be(w), K=k, TT=tt, Ke=digest[:16], Ka=digest[16:],
                          **confirmations(digest[16:], tt, aad)))
    return result, peers, parts


def accepts(data, command, sub, size):
    return data[:4] == frame(sub, b"", command) and len(data) == 4 + size


def eligible_link(caps, claiming, subscribed=True):
    required = ((protocol.OD_BLE_CLAIM_WRITE_MIN, protocol.OD_BLE_CLAIM_NOTIFY_MIN,
                 protocol.OD_BLE_CLAIM_MTU_MIN) if claiming else
                (protocol.OD_SEC2_AUTH_WRITE_MIN, protocol.OD_SEC2_AUTH_NOTIFY_MIN,
                 protocol.OD_SEC2_AUTH_MTU_MIN))
    return subscribed and all(v is not None and v >= need for v, need in zip(caps, required))


class ClaimVectors(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = json.loads((HERE / "ble_claim_vectors.json").read_text())
        cls.cases = json.loads((HERE / "ble_claim_credentials.json").read_text())
        cls.inputs = cls.data["input"]
        cls.expected = cls.data["expected"]
        cls.uid, cls.h, cls.d = (bytes.fromhex(cls.inputs[k]) for k in ("uid", "H", "D"))

    def test_fragment_limits(self):
        self.assertEqual(protocol.OD_SEC2_FRAGMENT_GAP_MS, 5000)
        # The first HELLO write may end before the negotiated ceiling.
        hello = bytes.fromhex(self.expected["success"][0]["install"]["hello"])
        parts = [hello[4:5], hello[5:8], hello[8:]]
        self.assertEqual([len(chunk) for chunk in parts], [1, 3, 78])
        self.assertEqual(parts[1][0], 86)
        self.assertEqual(b"".join(parts), hello[4:])

    def test_compact_framing(self):
        self.assertEqual((protocol.OD_SEC2_FRAG_MAX_MIN, protocol.OD_SEC2_FRAG_MAX_MAX), (20, 244))
        self.assertEqual(len(self.h) + 1, protocol.OD_BLE_CLAIM_START_FRAG_LEN)
        row = self.expected["success"][0]
        install = row["install"]
        for limit, packet, markers, last_size in (
            (20, self.expected["ready"], [0, 1, 2, 3, 4, 0x85], 17),
            (20, row["submit"], [0, 1, 2, 3, 4, 5, 0x86], 5),
            (20, self.expected["wrong"][0]["mismatch"], [0, 1, 2, 3, 0x84], 8),
            (20, row["proof"], [0, 0x81], 20),
            (20, install["hello"], [0, 1, 2, 3, 4, 0x85], 6),
            (20, install["hello_reply"], [0, 1, 2, 3, 4, 0x85], 5),
            (20, install["finish"], [0x80], 20),
            (20, install["finish_reply"], [0, 0x81], 6),
            (85, install["hello"], [0, 0x81], 5),
            (85, install["hello_reply"], [0x80], 85),
            (100, row["submit"], [0, 0x81], 5),
        ):
            size = len(bytes.fromhex(packet)) - 4
            chunk = limit - 4
            self.assertEqual([i | (0x80 if off + chunk >= size else 0)
                              for i, off in enumerate(range(0, size, chunk))], markers)
            self.assertEqual(size - chunk * (len(markers) - 1) + 4, last_size)

    def test_revision(self):
        self.assertEqual((protocol.OD_PROTOCOL_VERSION_MAJOR, protocol.OD_PROTOCOL_VERSION_MINOR,
                          protocol.OD_IDENT_PROTO_MINOR_MAX), (4, 2, 10))
        self.assertEqual(protocol.OD_SLIDESHOW_PROTO_MINOR, 10)
        self.assertEqual(protocol.OD_STANDARD_PROTO_MINOR, 9)
        self.assertEqual((protocol.OD_SEC2_VERSION, protocol.OD_SEC2_STATUS_LEN), (2, 19))
        self.assertEqual((protocol.OD_SEC_ERR_ACCEPT_PENDING, protocol.OD_SEC_ERR_UNSUPPORTED),
                         (0x10, 0x11))
        self.assertEqual((protocol.CMD_BLE_CLAIM, protocol.CMD_BLE_CLAIM_V2), (89, 90))

    def test_rfc9382_appendix_b(self):
        vector = self.data["rfc9382"]
        result = exchange(b"server", b"client", *(int(vector[k], 16) for k in ("w", "x", "y")))
        result.update(confirm(result, b""))
        self.assertEqual(hex_map(result), vector)

    def test_attempts(self):
        values = self.inputs
        self.assertRegex(values["digits"], r"^0[0-9]{5}$")
        self.assertEqual(len(set(values["x"] + values["y"])), 6)
        self.assertEqual(self.expected["transaction"], (self.h + self.d).hex())
        self.assertEqual(self.expected["start"], frame(protocol.OD_BLE_CLAIM_KIND_START, self.h).hex())
        first_b = bytes.fromhex(self.expected["success"][0]["B"])
        ready = self.uid + self.d + struct.pack("<I", values["remaining_ms"]) + first_b
        self.assertEqual(self.expected["ready"], frame(protocol.OD_BLE_CLAIM_KIND_READY, ready).hex())
        for i in (1, 2, 3):
            for wrong in (False, True):
                row = self.expected["wrong" if wrong else "success"][i-1]
                result, (host, device), parts = project(values, i, wrong)
                self.assertEqual(hex_map(host), row["host"])
                self.assertEqual(result["B"].hex(), self.expected["success"][i-1]["B"])
                submit = getattr(protocol, f"OD_BLE_CLAIM_KIND_SUBMIT_{i}")
                result["submit"] = frame(submit, result["A"] + host["cA"])
                self.assertEqual(hmac.compare_digest(host["cA"], device["cA"]), not wrong)
                if wrong:
                    self.assertEqual(hex_map(device), row["display"])
                    payload = struct.pack("<BH", 3-i, 600 if i == 3 else 0)
                    if i < 3:
                        payload += bytes.fromhex(self.expected["success"][i]["B"])
                    result["mismatch"] = frame(getattr(protocol, f"OD_BLE_CLAIM_KIND_MISMATCH_{i}"), payload)
                    self.assertEqual(hex_map(result), {k: v for k, v in row.items() if k not in ("host", "display")})
                    continue
                self.assertEqual(host, device)
                result["proof"] = frame(getattr(protocol, f"OD_BLE_CLAIM_KIND_PROOF_{i}"), device["cB"])
                result["J"] = sha(fields(result["AAD"], host["cA"], device["cB"]))
                result["owner"] = kdf(host["Ke"], b"OD/claim/2/owner" + result["J"], 16)
                self.assertEqual(hex_map(result), {k: v for k, v in row.items()
                                                   if k not in ("host", "install", "ordinary")})
                self.check_context(host, parts)
                self.check_auth(result["owner"], row)

    def test_same_ordinal_replay(self):
        # Keep A fixed to verify the literal old SUBMIT against a new H and B.
        # The previous PROOF also has the expected ordinal and complete framing.
        later = dict(self.inputs, H=flip(self.h).hex(),
                     y=[be(int(k, 16) + 1).hex() for k in self.inputs["y"]])
        for i, row in enumerate(self.expected["success"], 1):
            submit, proof = bytes.fromhex(row["submit"]), bytes.fromhex(row["proof"])
            self.assertTrue(accepts(submit, 0x5A, 0x10 + i, 97))
            self.assertTrue(accepts(proof, 0x5A, 0xA0 + i, 32))
            result, (host, display), _ = project(later, i, False)
            self.assertEqual(submit[4:69], result["A"])
            self.assertNotEqual(result["B"].hex(), row["B"])
            self.assertEqual(host, display)
            self.assertFalse(hmac.compare_digest(submit[69:], display["cA"]))
            self.assertFalse(hmac.compare_digest(proof[4:], host["cB"]))

    def check_context(self, peer, parts):
        changes = [parts[:i] + [flip(value)] + parts[i+1:] for i, value in enumerate(parts)]
        for j, k in ((1, 2), (11, 12)):
            swapped = parts.copy()
            swapped[j], swapped[k] = parts[k], parts[j]
            changes.append(swapped)
        for altered in changes:
            proof = confirmations(peer["Ka"], peer["TT"], sha(fields(*altered)))
            for tag in ("cA", "cB"):
                self.assertFalse(hmac.compare_digest(proof[tag], peer[tag]))
        for tag in ("cA", "cB"):
            self.assertFalse(hmac.compare_digest(flip(peer[tag]), peer[tag]))

    def check_auth(self, key, row):
        for mode in ("install", "ordinary"):
            actual = session(self.inputs["auth"], self.uid, key, mode == "install")
            self.assertEqual(hex_map(actual), row[mode])
            self.assertEqual(len(actual["Ta"]), 178)
            self.assertEqual(actual["Ta"][10:18], bytes.fromhex(self.cases["records"]["A"]["uid"]))
            for tag in ("tag_c", "tag_d"):
                self.assertNotEqual(row["install"][tag], row["ordinary"][tag])
                self.assertFalse(hmac.compare_digest(flip(actual[tag]), actual[tag]))
            for offset in (0, 8, 9, 10, 18, 82, 146, 162):
                changed = actual["Ta"][:offset] + flip(actual["Ta"][offset:])
                for label in ("c", "d"):
                    tag = derive(actual["PRK"], ("OD2/auth-" + label).encode(), changed)
                    self.assertNotEqual(actual["tag_" + label], tag)

    def test_invalid_scalars(self):
        for n in (0, Q, Q+1):
            with self.assertRaisesRegex(ValueError, "invalid scalar"):
                exchange(b"server", b"client", n, 1, 1)

    def test_points(self):
        first = self.expected["success"][0]
        for case in self.data["invalid_shares"]:
            if "reduced" in case:
                raw = bytes.fromhex(case["bytes"])
                x = int.from_bytes(raw[1:33], "big")
                y = int.from_bytes(raw[33:], "big")
                self.assertTrue(x >= P or y >= P)
                self.assertEqual(encode((x % P, y % P)).hex(), case["reduced"])
                self.assertEqual(curve(x % P), y*y % P)
            with self.subTest(case=case["name"]), self.assertRaisesRegex(ValueError, case["reject"]):
                unmask(bytes.fromhex(case["bytes"]), bytes.fromhex(first["B"]),
                       multiply(int(first["host"]["w"], 16), M))

    def test_capacity(self):
        for claiming, caps in ((True, [101, 97, 104]), (False, [86, 85, 89])):
            self.assertTrue(eligible_link(caps, claiming))
            self.assertFalse(eligible_link(caps, claiming, False))
            self.assertTrue(eligible_link([*caps[:2], 247], claiming))
            for i in range(3):
                for value in (caps[i] - 1, None):
                    self.assertFalse(eligible_link(caps[:i] + [value] + caps[i+1:], claiming))

    def test_whole_values(self):
        e = self.expected
        for name, sample in (("start", e["start"]), ("ready", e["ready"]),
                             ("submit", e["success"][0]["submit"]), ("proof", e["success"][0]["proof"]),
                             ("mismatch_retry", e["wrong"][0]["mismatch"]),
                             ("mismatch_final", e["wrong"][2]["mismatch"]),
                             ("refused", self.data["unsupported"]), ("error", self.data["error"]["state"])):
            packet = bytes.fromhex(sample)
            size = getattr(protocol, "OD_BLE_CLAIM_" + name.upper() + "_LEN")
            self.check_packet(packet, protocol.CMD_BLE_CLAIM_V2, packet[2], size)
        auth = e["success"][0]["install"]
        for name, size in (("hello", 82), ("hello_reply", 81), ("finish", 16), ("finish_reply", 18)):
            self.check_packet(bytes.fromhex(auth[name]), protocol.CMD_SEC_AUTH,
                              1 if name.startswith("hello") else 2, size)
        for ceiling, valid in ((84, False), (85, True), (86, True), (244, True), (245, False)):
            self.assertEqual(protocol.OD_SEC2_AUTH_CEILING_MIN <= ceiling <= protocol.OD_SEC2_AUTH_CEILING_MAX,
                             valid)

    def check_packet(self, packet, command, sub, size):
        self.assertTrue(accepts(packet, command, sub, size))
        for bad in (packet[:-1], packet + b"\0", flip(packet), packet[:2] + flip(packet[2:]),
                    packet[:3] + b"\0" + packet[4:], packet[:3] + flip(packet[3:])):
            self.assertFalse(accepts(bad, command, sub, size))

    def test_status_refusal(self):
        reasons = ("ELIGIBLE", "CHECKING_STORAGE", "LOCKED", "CLAIMED", "GENERATION_EXHAUSTED",
                   "BUSY", "CONFIGURE", "UNUSABLE", "RATE_LIMITED", "UNSUPPORTED")
        self.assertEqual([getattr(protocol, "OD_BLE_CLAIM_REASON_" + r) for r in reasons], list(range(10)))
        self.assertEqual(len(self.data["status"]), 9)
        for reason, row in enumerate(self.data["status"]):
            state = {1: 3, 2: 3, 3: 2}.get(reason, 0)
            wait = 594 if reason == 8 else 0
            self.assertEqual(row["reason"], reason)
            self.assertEqual(bytes.fromhex(row["status"]), struct.pack(
                "<BBBBBH8sHBB", 0, protocol.CMD_SEC_STATUS, 2, state,
                protocol.OD_SEC2_SFLAG_CLAIM_V2, wait, self.uid, 3600, 3, reason))
            refusal = frame(protocol.OD_BLE_CLAIM_KIND_REFUSED, struct.pack("<BH", reason, wait))
            self.assertEqual(row["refused"], refusal.hex() if reason else None)
        self.assertEqual(bytes.fromhex(self.data["disabled"]),
                         struct.pack("<BBBBBH8sHBB", 0, 84, 2, 2, 0, 0, self.uid, 3600, 3, 0))
        self.assertEqual(self.data["unsupported"], frame(protocol.OD_BLE_CLAIM_KIND_REFUSED,
                                                        bytes([9, 0, 0])).hex())

    def test_admission_wait(self):
        def remaining(now, history, cooldown):
            active = [t for t in history if now - t < 600000]
            rolling = min(active) + 600000 if len(active) >= 3 else 0
            return (max(now, rolling, cooldown) - now + 999) // 1000

        history = [0, 200000, 590000]
        for settlement, expected in ((595000, 600), (620000, 0)):
            active = [t for t in history if settlement - t < 600000]
            cooldown = settlement + 600000 if len(active) == 3 else 0
            self.assertEqual(remaining(settlement, history, cooldown), expected)
            if cooldown:
                wait = remaining(601000, history, cooldown)
                self.assertEqual(wait, int.from_bytes(bytes.fromhex(self.data["status"][8]["status"])[5:7], "little"))
                self.assertEqual(remaining(cooldown - 1, history, cooldown), 1)
                self.assertEqual(remaining(cooldown, history, cooldown), 0)
        self.assertEqual(remaining(599999, history, 0), 1)
        self.assertEqual(remaining(600000, history, 0), 0)

    def test_dispatch(self):
        start = bytes.fromhex(self.expected["start"])
        submit = bytes.fromhex(self.expected["success"][0]["submit"])
        self.assertEqual(start[4:8], bytes.fromhex("00000001"))
        for request, reply in self.data["legacy"].items():
            raw = bytes.fromhex(request)
            self.assertIn(raw[1], (protocol.CMD_SEC_CLAIM, protocol.CMD_BLE_CLAIM))
            self.assertEqual(bytes.fromhex(reply), bytes([255, raw[1], raw[2] if len(raw) > 2 else 0,
                                                          protocol.OD_SEC_ERR_UNSUPPORTED]))
        errors = self.data["error"]
        for name in ("malformed", "state", "bad_point", "crypto", "transport", "draw", "absent"):
            sub = 0 if name == "absent" else 17 if name in ("state", "bad_point", "crypto") else 16
            symbol = "MALFORMED" if not sub else name.upper()
            code = getattr(protocol, "OD_BLE_CLAIM_ERROR_" + symbol)
            self.assertEqual(errors[name], frame(protocol.OD_BLE_CLAIM_KIND_ERROR, bytes([sub, code])).hex())
        self.assertEqual(errors["storage"], bytes([255, 86, 2, protocol.OD_SEC_ERR_STORAGE_ERROR]).hex())

        # Model only dispatchable inputs on a live connection before calculation.
        admissions = []

        def dispatch(request, ble=True, capable=True, session=True, ordinal=None):
            sub = request[2] if len(request) > 2 else 0
            if request[1] in (85, 89):
                return bytes([255, request[1], sub, 17 if ble else 15]).hex()
            if not ble:
                reason = 15
            elif sub == 16 and not capable:
                return self.data["unsupported"]
            elif sub == 16 and accepts(request, 90, 16, 12) and any(request[4:8]):
                if session:
                    return frame(145, bytes([protocol.OD_BLE_CLAIM_REASON_CLAIMED, 0, 0])).hex()
                admissions.append(request)
                return self.expected["ready"]
            elif sub in (17, 18, 19) and accepts(request, 90, sub, 97):
                if ordinal and sub == 16 + ordinal:
                    return "calculate"
                reason = 2
            else:
                reason = 1
            return frame(159, bytes([sub, reason])).hex()

        self.assertEqual(dispatch(start), "005a9180030000")
        for raw, reply in self.data["legacy"].items():
            self.assertEqual(dispatch(bytes.fromhex(raw)), reply)
            self.assertEqual(dispatch(bytes.fromhex(raw), ble=False), reply[:-2] + "0f")
        self.assertEqual(dispatch(start, capable=False), self.data["unsupported"])
        self.assertEqual(dispatch(start, ble=False), errors["transport"])
        self.assertEqual(dispatch(start[:4] + bytes(4) + start[8:]), errors["malformed"])
        self.assertEqual(dispatch(start[:3] + bytes(30)), errors["malformed"])
        self.assertEqual(dispatch(start[:2]), errors["absent"])
        self.assertEqual(dispatch(submit), errors["state"])
        self.assertEqual(dispatch(submit, session=False, ordinal=2), errors["state"])
        self.assertEqual(dispatch(submit, session=False, ordinal=1), "calculate")
        self.assertEqual(admissions, [])
        self.assertEqual(dispatch(start, session=False), self.expected["ready"])
        self.assertEqual(admissions, [start])

    def test_ready_sample(self):
        accepted = bytes.fromhex(self.expected["ready"])
        for r, valid in ((0, False), (1, True), (180000, True), (180001, False)):
            self.assertEqual(0 < r <= protocol.OD_BLE_CLAIM_DEADLINE_MS, valid)
        rejected = accepted[:28] + struct.pack("<I", self.inputs["remaining_ms"] + 1) + accepted[32:]
        self.assertEqual(accepted[32:], rejected[32:])
        for i, row in enumerate(self.expected["success"], 1):
            _, _, parts = project(self.inputs, i, False)
            self.assertEqual(parts[9], accepted[28:32])
            parts[9] = rejected[28:32]
            self.assertNotEqual(sha(fields(*parts)).hex(), row["AAD"])

    def test_finish_on_reserved_connection(self):
        row = self.expected["success"][2]
        auth = row["install"]
        submitted = bytes.fromhex(auth["finish"])
        expected_tag = bytes.fromhex(auth["tag_c"])
        admissions = [0, 200000, 590000]
        accepted = []

        def finish(link, now, packet):
            if now - admissions[-1] >= protocol.OD_BLE_CLAIM_DEADLINE_MS:
                return None
            if accepted or link != 7:
                return "no write"
            if not accepts(packet, 86, 2, 16):
                return "ff560201"
            if not hmac.compare_digest(expected_tag, packet[4:]):
                return "ff560207"
            accepted.append(row["owner"])
            return "write"

        self.assertEqual(finish(6, 600000, submitted), "no write")
        self.assertIsNone(finish(7, 770000, submitted))
        self.assertEqual(finish(7, 599999, submitted), "write")
        self.assertEqual(finish(7, 599999, submitted), "no write")
        self.assertEqual(accepted, [row["owner"]])

    def test_sequences(self):
        # Third admitted START while two prior failed admissions are still recent.
        for success, rounds, writes in ((1, 4, 1), (2, 5, 1), (3, 6, 1), (None, 4, 0)):
            transcript = [(self.expected["start"], self.expected["ready"])]
            for i in (1, 2, 3):
                if i == success:
                    row = self.expected["success"][i-1]
                    transcript.append((row["submit"], row["proof"]))
                    auth = row["install"]
                    self.assertTrue(bytes.fromhex(auth["hello_reply"])[4] & protocol.OD_SEC2_DFLAG_INSTALL)
                    transcript.extend([(auth["hello"], auth["hello_reply"]), (auth["finish"], auth["finish_reply"])])
                    break
                row = self.expected["wrong"][i-1]
                mismatch = bytes.fromhex(row["mismatch"])
                self.assertTrue(accepts(mismatch, 90, 176+i, 68 if i < 3 else 3))
                self.assertEqual(struct.unpack("<BH", mismatch[4:7]), (3-i, 0 if i < 3 else 600))
                transcript.append((row["submit"], row["mismatch"]))
            self.assertEqual(len(transcript), rounds)
            self.assertEqual(sum(req.startswith("00560280") for req, _ in transcript), writes)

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
