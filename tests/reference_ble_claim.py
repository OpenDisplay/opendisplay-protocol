#!/usr/bin/env python3
"""Second calculation of the public fixtures using PyCryptodomeX, for tests only."""

import json
from pathlib import Path
import struct
from unittest import TestCase

from Cryptodome.Cipher import AES
from Cryptodome.Hash import CMAC, HMAC, SHA256
from Cryptodome.Protocol.KDF import HKDF
from Cryptodome.PublicKey import ECC


def point(compressed):
    return ECC.import_key(bytes.fromhex(compressed), curve_name="P-256").pointQ


M = point("02886e2f97ace46e55ba9dd7242579f2993b64e16ef3dcab95afd497333d8fa12f")
N = point("03d8bbd6c639c62937b04d997f38c3770719c629d7014d49a24b4f98baa1292b49")
ORDER = 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551


def public(d):
    return ECC.construct(curve="P-256", d=d).pointQ


def sec1(p):
    return ECC.construct(curve="P-256", point_x=p.x, point_y=p.y).export_key(format="SEC1")


def pack(*parts):
    out = bytearray()
    for part in parts:
        out.extend(len(part).to_bytes(8, "little"))
        out.extend(part)
    return bytes(out)


def digest(data):
    return SHA256.new(data).digest()


def expand(seed, label, suffix, size):
    return HKDF(seed, size, bytes(32), SHA256, context=b"OD/claim/2/" + label + suffix)


def hexes(**values):
    return {k: v.hex() for k, v in values.items()}


def attempt(inputs, ordinal, wrong):
    uid, h, d = (bytes.fromhex(inputs[k]) for k in ("uid", "H", "D"))
    x, y = (bytes.fromhex(inputs[k][ordinal - 1]) for k in ("x", "y"))
    a, b = int.from_bytes(x, "big"), int.from_bytes(y, "big")
    ia, ib = b"OD/claim/2/host", b"OD/claim/2/display" + uid
    r = struct.pack("<I", inputs["remaining_ms"])

    def password(which):
        wide = expand(inputs[which].encode(), b"password", uid + d, 40)
        return wide, int.from_bytes(wide, "big") % ORDER

    wh, sh = password("wrong_digits" if wrong else "digits")
    wd, sd = password("digits")
    first = public(b) + N * sd
    second = public(a) + M * sh
    A, B = sec1(second), sec1(first)
    context = pack(b"OD/claim/2/create-owner", ia, ib, b"\2", b"\2", b"\1",
                   uid, h, d, r, bytes([ordinal]), A, B)
    aad = digest(context)

    def peer(wide, scalar, shared):
        w = scalar.to_bytes(32, "big")
        k = sec1(shared)
        tt = pack(ia, ib, A, B, k, w)
        ke, ka = digest(tt)[:16], digest(tt)[16:]
        keys = expand(ka, b"ConfirmationKeys", aad, 32)
        return hexes(wide=wide, w=w, K=k, TT=tt, Ke=ke, Ka=ka, KcA=keys[:16], KcB=keys[16:],
                     cA=HMAC.new(keys[:16], tt, SHA256).digest(),
                     cB=HMAC.new(keys[16:], tt, SHA256).digest())

    host = peer(wh, sh, (first + -(N * sh)) * a)
    device = peer(wd, sd, (second + -(M * sd)) * b)
    result = hexes(x=x, y=y, A=A, B=B, C=context, AAD=aad,
                   submit=bytes([0, 90, 16 + ordinal, 128]) + A + bytes.fromhex(host["cA"]))
    result["host"] = host
    if wrong:
        result["display"] = device
        if host["cA"] == device["cA"]:
            raise ValueError("wrong digits accepted")
        if ordinal < 3:
            next_y = int(inputs["y"][ordinal], 16)
            body = bytes([3 - ordinal, 0, 0]) + sec1(public(next_y) + N * sd)
        else:
            body = bytes.fromhex("005802")  # Third failed admission settles at handoff.
        result["mismatch"] = (bytes([0, 90, 176 + ordinal, 128]) + body).hex()
    else:
        TestCase().assertEqual(host, device)
        ca, cb, ke = (bytes.fromhex(host[k]) for k in ("cA", "cB", "Ke"))
        j = digest(pack(aad, ca, cb))
        owner = expand(ke, b"owner", j, 16)
        result.update(hexes(J=j, owner=owner, proof=bytes([0, 90, 160 + ordinal, 128]) + cb))
    return result


def auth(inputs, uid, key, flags):
    dc, dd, nc, nd = (bytes.fromhex(inputs[k]) for k in ("dc", "dd", "Nc", "Nd"))
    client, display = public(int.from_bytes(dc, "big")), public(int.from_bytes(dd, "big"))
    qc, qd = sec1(client)[1:], sec1(display)[1:]
    z = int((client * int.from_bytes(dd, "big")).x).to_bytes(32, "big")
    ctx = b"OD2/auth" + bytes([2, flags]) + uid + qc + qd + nc + nd

    def cmac(k, msg):
        return CMAC.new(k, msg, ciphermod=AES).digest()

    def derive(k, purpose, transcript):
        return cmac(k, b"\1OD2/" + purpose + b"\0" + transcript + b"\0\x80")

    ext = derive(key, b"k-ext", uid)
    prk = cmac(ext, z)
    c, d, h2d, d2h, sid = [derive(prk, purpose, ctx)
                           for purpose in (b"auth-c", b"auth-d", b"h2d", b"d2h", b"sid")]
    return hexes(dc=dc, dd=dd, Qc=qc, Qd=qd, Nc=nc, Nd=nd, Z=z, Ta=ctx, K_ext=ext, PRK=prk,
                 tag_c=c, tag_d=d, h2d=h2d, d2h=d2h, sid=sid,
                 hello=bytes.fromhex("005601800256") + qc + nc,
                 hello_reply=bytes.fromhex("00560180") + bytes([flags]) + qd + nd,
                 finish=bytes.fromhex("00560280") + c,
                 finish_reply=bytes.fromhex("00560280") + d + struct.pack("<H", 3600))


def calculate(inputs):
    correct = [attempt(inputs, i, False) for i in range(1, 4)]
    wrong = [attempt(inputs, i, True) for i in range(1, 4)]
    uid, h, d = (bytes.fromhex(inputs[k]) for k in ("uid", "H", "D"))
    r = struct.pack("<I", inputs["remaining_ms"])
    result = hexes(start=bytes.fromhex("005a1080") + h, transaction=h + d,
                   ready=bytes.fromhex("005a9080") + uid + d + r + bytes.fromhex(correct[0]["B"]))
    for row in correct:
        for purpose, flags in (("install", 19), ("ordinary", 3)):
            row[purpose] = auth(inputs["auth"], uid, bytes.fromhex(row["owner"]), flags)
    return dict(result, success=correct, wrong=wrong)


if __name__ == "__main__":
    data = json.loads(Path(__file__).with_name("ble_claim_vectors.json").read_text())
    TestCase().assertEqual(calculate(data["input"]), data["expected"])
    print("Independent claim and SEC_AUTH calculations agree on all expected bytes")
