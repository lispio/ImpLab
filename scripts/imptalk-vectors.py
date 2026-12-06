#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test vectors of ImpTalk v1, worked out from the description of the protocol only.

    python3 scripts/imptalk-vectors.py

A second implementation of ImpTalk, in plain Python (no packages), written from the description of the format
(doc/imptalk.md; until it is done, the comments of include/implab/imptalk.h and imptalk_ble.h), not from the C
code. It prints the bytes of every message for fixed keys and data. The same bytes are in the specification and in
tests/lib/imptalk (test_vectors), which checks that lib/imptalk makes exactly them: if both agree, the description
is enough to write a node or a nexus from scratch.

The key pair of each side is fixed here (the private keys of RFC 7748, section 6.1: Alice is the nexus, Bob the
node); a real join draws new ones every time.
"""

import hashlib
import hmac
import struct

# ---- X25519 (RFC 7748) ----

P = 2**255 - 19
A24 = 121665


def x25519(scalar, u):
    """X25519 of a 32-byte scalar and a 32-byte u-coordinate (RFC 7748, section 5)."""
    k = bytearray(scalar)
    k[0] &= 248
    k[31] &= 127
    k[31] |= 64
    k = int.from_bytes(k, "little")
    x1 = int.from_bytes(u, "little") & ((1 << 255) - 1)
    x2, z2, x3, z3, swap = 1, 0, x1, 1, 0
    for t in reversed(range(255)):
        bit = (k >> t) & 1
        swap ^= bit
        if swap:
            x2, x3, z2, z3 = x3, x2, z3, z2
        swap = bit
        a, b = x2 + z2, x2 - z2
        aa, bb = a * a, b * b
        e = aa - bb
        c, d = x3 + z3, x3 - z3
        da, cb = d * a, c * b
        x3 = (da + cb) ** 2 % P
        z3 = x1 * (da - cb) ** 2 % P
        x2 = aa * bb % P
        z2 = e * (aa + A24 * e) % P
    if swap:
        x2, z2 = x3, z3
    return (x2 * pow(z2, P - 2, P) % P).to_bytes(32, "little")


def public_key(private):
    return x25519(private, (9).to_bytes(32, "little"))


# ---- the key of the pair, the tag, the signature ----

def hkdf_sha256(salt, ikm, info, length):
    """HKDF with SHA-256 (RFC 5869)."""
    prk = hmac.new(salt, ikm, hashlib.sha256).digest()
    out, block, i = b"", b"", 1
    while len(out) < length:
        block = hmac.new(prk, block + info + bytes([i]), hashlib.sha256).digest()
        out += block
        i += 1
    return out[:length]


def pair_key(own_private, other_public, node_uuid, nexus_public, node_public):
    """The 32-byte key both sides work out: HKDF-SHA256 of the X25519 secret, salt node_uuid,
    info "implab imptalk v1" + the nexus's public key + the node's public key."""
    secret = x25519(own_private, other_public)
    return hkdf_sha256(node_uuid, secret, b"implab imptalk v1" + nexus_public + node_public, 32)


def tag_of(key):
    """The tag of the pair: the first 2 bytes of HMAC-SHA256 of "implab imptalk tag" with the key."""
    return hmac.new(key, b"implab imptalk tag", hashlib.sha256).digest()[:2]


def seal(key, body):
    """A signed message: the body, the tag, then HMAC-SHA256 of everything before it, cut to 8 bytes."""
    signed = body + tag_of(key)
    return signed + hmac.new(key, signed, hashlib.sha256).digest()[:8]


# ---- the messages (little endian) ----

VERSION = 1


def readings(key, node_id, counter, age_s, values):
    body = struct.pack("<BBHIHB", VERSION, 1, node_id, counter, age_s, len(values))
    for sensor, quantity, value in values:
        body += struct.pack("<BBi", sensor, quantity, value)
    return seal(key, body)


def join_request(node_uuid, node_type):
    code = node_type.encode("ascii")
    return struct.pack("<BB", VERSION, 2) + node_uuid + bytes([len(code)]) + code


def command(key, node_id, counter, code, arg):
    return seal(key, struct.pack("<BBHIBi", VERSION, 3, node_id, counter, code, arg))


def status(key, node_id, counter, cmd_counter, result, firmware, uptime_s, interval_s, power, battery_mv, rssi,
           error):
    body = struct.pack("<BBHIIH", VERSION, 4, node_id, counter, cmd_counter, result) + bytes(firmware)
    body += struct.pack("<IHBHbH", uptime_s, interval_s, power, battery_mv, rssi, error)
    return seal(key, body)


def events(key, node_id, counter, age_s, priority, entries):
    body = struct.pack("<BBHIHBB", VERSION, 5, node_id, counter, age_s, priority, len(entries))
    for code, flags, arg in entries:
        body += struct.pack("<HBi", code, flags, arg)
    return seal(key, body)


def ack(key, node_id, counter, rssi):
    return seal(key, struct.pack("<BBHIb", VERSION, 6, node_id, counter, rssi))


def field(key, value):
    return bytes([key, len(value)]) + value


def node_info_fields(firmware, node_type, board, link, power, battery_mv, interval_s, description):
    """The list of fields of the node information: key (1), length (1), value; texts without a terminator."""
    out = field(1, bytes(firmware)) + field(2, node_type.encode()) + field(3, board.encode())
    out += field(4, link.encode()) + field(5, struct.pack("<BH", power, battery_mv))
    out += field(6, struct.pack("<H", interval_s))
    if description:
        out += field(7, description.encode())
    return out


def node_info_parts(key, node_id, first_counter, fields):
    """The fields cut into parts of at most 31 bytes, one signed message each, counters one after another."""
    chunks = [fields[i:i + 31] for i in range(0, len(fields), 31)]
    return [seal(key, struct.pack("<BBHIBB", VERSION, 7, node_id, first_counter + n, n, len(chunks)) + chunk)
            for n, chunk in enumerate(chunks)]


def join_info(types, node_public, node_uuid, quantities):
    return struct.pack("<BB", VERSION, len(types)) + bytes(types) + node_public + node_uuid + quantities.encode()


# ---- over BLE: one Service Data entry (AD type 0x21) ----

# 9d2c641c-0000-447b-a1c1-5e9bc690641c, written as on the air (the bytes of the UUID in reverse order).
SERVICE_UUID = bytes.fromhex("9d2c641c0000447ba1c15e9bc690641c")[::-1]


def ble_entry(messages):
    """The data of the entry: the UUID, then every message after one byte of its length."""
    return SERVICE_UUID + b"".join(bytes([len(m)]) + m for m in messages)


def ble_ad(messages):
    """The whole AD structure as on the air: length (type and data), type 0x21, data."""
    data = ble_entry(messages)
    return bytes([1 + len(data), 0x21]) + data


# ---- the vectors ----

def show(name, data, note=""):
    print(f"{name} ({len(data)} B){': ' + note if note else ''}")
    print(f"  {data.hex()}")


def main():
    # RFC 7748, section 6.1.
    nexus_private = bytes.fromhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a")
    node_private = bytes.fromhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb")
    nexus_public = public_key(nexus_private)
    node_public = public_key(node_private)
    # The public keys of RFC 7748: a check of the X25519 here.
    assert nexus_public.hex() == "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"
    assert node_public.hex() == "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f"

    node_uuid = bytes.fromhex("315caf816c1e4a2b9d3f0123456789ab")
    key = pair_key(nexus_private, node_public, node_uuid, nexus_public, node_public)
    assert key == pair_key(node_private, nexus_public, node_uuid, nexus_public, node_public), "the same on both sides"

    print("ImpTalk v1 test vectors (scripts/imptalk-vectors.py); bytes in hex, in the order they are sent\n")
    show("nexus private key (RFC 7748 Alice)", nexus_private)
    show("nexus public key", nexus_public)
    show("node private key (RFC 7748 Bob)", node_private)
    show("node public key", node_public)
    show("node_uuid", node_uuid, "315caf81-6c1e-4a2b-9d3f-0123456789ab")
    show("key of the pair", key)
    show("tag of the pair", tag_of(key))
    print()

    show("1 readings", readings(key, 3, 70000, 5, [(0, 0, 2137), (0, 1, -482)]),
         "node 3, counter 70000, age 5 s, sensor 0: quantity 0 = 2137, quantity 1 = -482")
    show("1 readings with a sensor error", readings(key, 3, 70001, 0, [(1, 255, 1201)]),
         "node 3, counter 70001, sensor 1: quantity 255 (error) = 1201 (E1201)")
    show("2 join request", join_request(node_uuid, "IL-TH1"), "node type IL-TH1")
    show("3 command", command(key, 3, 7, 2, 60), "node 3, nexus counter 7, set_interval (2), argument 60")
    show("4 status", status(key, 3, 70002, 7, 0, (0, 1, 0, 0), 3600, 60, 0, 0, -60, 0),
         "node 3, counter 70002, answer to command 7: done, firmware 0.1.0.0, uptime 3600 s, interval 60 s, "
         "mains, RSSI -60, no error")
    show("5 events", events(key, 3, 70003, 12, 1, [(201, 0, 1), (2504, 1, 701)]),
         "node 3, counter 70003, oldest 12 s ago, priority high: S0201 argument 1 (power_on); "
         "E2504 ended, argument 701 (70.1 C)")
    show("6 acknowledgement", ack(key, 3, 70000, -63), "node 3, message 70000, heard at -63 dBm")
    fields = node_info_fields((0, 1, 0, 0), "IL-TH1", "xiao_esp32c6", "BLE", 0, 0, 10,
                              "temperature and humidity (AHT10)")
    show("7 node information: the list of fields", fields,
         "firmware 0.1.0.0, IL-TH1, xiao_esp32c6, BLE, mains, 10 s, description")
    for n, part in enumerate(node_info_parts(key, 3, 70004, fields)):
        show(f"7 node information: part {n}", part, f"node 3, counter {70004 + n}")
    show("join information (GATT JOIN_INFO)",
         join_info([1, 4, 5, 7], node_public, node_uuid,
                   "i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0"),
         "sends 1, 4, 5, 7")
    show("JOIN_SET", nexus_public + struct.pack("<H", 3), "nexus public key, node_id 3")
    print()

    show("BLE entry of the node", ble_entry([readings(key, 3, 70000, 5, [(0, 0, 2137), (0, 1, -482)])]),
         "the readings above")
    show("BLE entry of the nexus", ble_entry([ack(key, 3, 70000, -63), command(key, 3, 7, 2, 60)]),
         "the acknowledgement and the command above, two messages to show the layout (for one node the nexus "
         "sends only the command: it also acknowledges)")
    show("BLE AD structure of the nexus", ble_ad([ack(key, 3, 70000, -63), command(key, 3, 7, 2, 60)]),
         "the same with its length and type 0x21")


if __name__ == "__main__":
    main()
