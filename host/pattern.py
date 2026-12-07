"""Deterministic OBC test records, also implemented in common/frame.h."""

import struct


def expected(slave: int, channel: int, offset: int, length: int, pattern="sequence") -> bytes:
    if offset < 0 or length < 0 or offset + length > 1 << 64:
        raise ValueError("invalid source byte interval")
    if pattern == "constant":
        return b"\xa5" * length
    if pattern == "ramp":
        block = bytes(range(256)) * ((length + 510) // 256)
        return block[offset % 256 : offset % 256 + length]
    if pattern != "sequence":
        raise ValueError("unknown source pattern")
    prefix = struct.pack(">2sHB3s", b"\xa5\x5a", slave, channel, b"\xc3\x3c\xe7")
    first, skip = divmod(offset, 16)
    records = (skip + length + 15) // 16
    block = b"".join(prefix + index.to_bytes(8, "big") for index in range(first, first + records))
    return block[skip : skip + length]
