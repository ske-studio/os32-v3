"""Matroska audio with four AAC frames per Xiph lace (stage 12b)."""
from struct import pack


def element(tag, body):
    return bytes.fromhex(tag) + pack(">H", 0x4000 | len(body)) + body


def mka(frames):
    header = element("1a45dfa3", element("4282", b"matroska") + element("4285", b"\x02"))
    info = element("1549a966", element("2ad7b1", bytes.fromhex("0f4240")))
    audio = element("b5", pack(">f", 44100)) + element("9f", b"\1")
    entry = element("d7", b"\1") + element("73c5", b"\1") + element("83", b"\2")
    entry += element("86", b"A_AAC") + element("63a2", b"\x12\x08") + element("e1", audio)
    tracks = element("1654ae6b", element("ae", entry))
    cluster = element("e7", b"\0")
    for i in range(0, len(frames), 4):
        group = frames[i:i+4]
        block = pack(">BhB", 0x81, round(i * 1024000 / 44100), 0x82 if len(group) > 1 else 0x80)
        if len(group) > 1:
            block += bytes([len(group) - 1])
            for frame in group[:-1]:
                full, tail = divmod(len(frame), 255)
                block += b"\xff" * full + bytes([tail])
        cluster += element("a3", block + b"".join(group))
    return header + element("18538067", info + tracks + element("1f43b675", cluster))
