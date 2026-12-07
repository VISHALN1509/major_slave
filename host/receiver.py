"""Receive one OBC forwarding session and report framing and source integrity."""

import argparse
import json
import socket
import struct
import sys
import time
import zlib
from dataclasses import asdict, dataclass

from .pattern import expected

HEADER = struct.Struct(">4sBBHIIQ")
TELEMETRY = struct.Struct(">QIIQ")
CRC = struct.Struct(">I")
DATA, METRICS = 1, 2
CAPACITY = 65536
UNKNOWN64, UNKNOWN32 = (1 << 64) - 1, (1 << 32) - 1


class FrameError(ValueError):
    pass


class Decoder:
    def __init__(self):
        self.pending = bytearray()

    def feed(self, chunk):
        # The I/O adapters call feed with at most 8 KiB, even for coalesced TCP frames.
        self.pending.extend(chunk)
        start = 0
        while len(self.pending) - start >= HEADER.size:
            magic, kind, channel, slave, size, cycle, offset = HEADER.unpack_from(self.pending, start)
            if magic != b"OBC1" or kind not in (DATA, METRICS) or channel >= 4:
                raise FrameError("invalid application frame header")
            if not 1 <= size <= CAPACITY or (kind == METRICS and size != TELEMETRY.size):
                raise FrameError(f"invalid application payload size {size}")
            end = start + HEADER.size + size
            if len(self.pending) < end + CRC.size:
                break
            if zlib.crc32(self.pending[start:end]) != CRC.unpack_from(self.pending, end)[0]:
                raise FrameError(f"CRC mismatch for source {slave}/{channel} at byte {offset}")
            yield kind, slave, channel, cycle, offset, bytes(self.pending[start + HEADER.size : end])
            start = end + CRC.size
        del self.pending[:start]

    def finish(self):
        if self.pending:
            raise FrameError(f"stream ended with {len(self.pending)} bytes of a partial frame")


@dataclass
class Channel:
    received: int = 0
    next_offset: int = 0
    frames: int = 0
    sequence_errors: int = 0
    pattern_errors: int = 0
    generated: int | None = None
    occupancy: int | None = None
    peak_sampled_occupancy: int | None = None
    lost: int | None = None
    cycle: int = 0
    cycle_us: int | None = None
    longest_reported_cycle_us: int | None = None


class Monitor:
    def __init__(self, verify_pattern=None):
        self.sources = {}
        self.verify_pattern = verify_pattern
        self.framing_errors = 0
        self.start = time.monotonic()

    def accept(self, kind, slave, channel, cycle, offset, payload):
        key = (slave, channel)
        if key not in self.sources and len(self.sources) >= 16:
            raise FrameError("session exceeded compact profile limit of 16 sources")
        state = self.sources.setdefault(key, Channel())
        state.cycle = cycle
        if kind == METRICS:
            generated, occupancy, cycle_us, lost = TELEMETRY.unpack(payload)
            if occupancy != UNKNOWN32 and occupancy > CAPACITY:
                raise FrameError("invalid occupancy in telemetry")
            state.generated = None if generated == UNKNOWN64 else generated
            state.occupancy = None if occupancy == UNKNOWN32 else occupancy
            state.cycle_us = None if cycle_us == UNKNOWN32 else cycle_us
            state.lost = None if lost == UNKNOWN64 else lost
            if state.occupancy is not None:
                state.peak_sampled_occupancy = max(state.peak_sampled_occupancy or 0, occupancy)
            if state.cycle_us is not None:
                state.longest_reported_cycle_us = max(state.longest_reported_cycle_us or 0, cycle_us)
            return
        if offset + len(payload) > 1 << 64:
            raise FrameError("frame exceeds 64-bit offset space")
        if state.next_offset != offset:
            state.sequence_errors += 1
        if self.verify_pattern and expected(slave, channel, offset, len(payload), self.verify_pattern) != payload:
            state.pattern_errors += 1
        state.received += len(payload)
        state.frames += 1
        state.next_offset = offset + len(payload)

    def report(self):
        received = sum(s.received for s in self.sources.values())
        elapsed = max(time.monotonic() - self.start, 1e-9)
        errors = sum(s.sequence_errors + s.pattern_errors for s in self.sources.values())
        return {
            "received": received,
            "host_payload_Bps": round(received / elapsed, 1),
            "integrity_errors": errors + self.framing_errors,
            "framing_errors": self.framing_errors,
            "sources": {f"{s}/{c}": asdict(v) for (s, c), v in sorted(self.sources.items())},
        }


def receive(read, monitor, interval=1.0, *, limit=None):
    decoder = Decoder()
    last = time.monotonic()
    try:
        while (chunk := read(8192)):
            for frame in decoder.feed(chunk):
                monitor.accept(*frame)
                if limit is not None and sum(s.received for s in monitor.sources.values()) >= limit:
                    # USB stays open between trials. Stop at a verified frame boundary.
                    return
            if interval > 0 and time.monotonic() - last >= interval:
                print(json.dumps(monitor.report()), flush=True)
                last = time.monotonic()
        decoder.finish()
    except FrameError:
        monitor.framing_errors += 1
        raise


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("--verify-pattern", choices=["sequence", "ramp", "constant"])
    parser.add_argument("--interval", type=float, default=1.0, help="seconds between JSON reports; 0 for final only")
    parser.add_argument("--serial", help="USB CDC port for Plan B (requires pyserial)")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--expect-bytes", type=int, help="exact expected aggregate payload for a finite run")
    parser.add_argument("--connections", type=int, default=1,
                        help="number of successive TCP streams in the same acquisition")
    parser.add_argument("--stop-at-count", action="store_true",
                        help="finish a live TCP trial at the first data frame reaching the expected count")
    args = parser.parse_args(argv)
    if args.expect_bytes is not None and args.expect_bytes <= 0:
        parser.error("--expect-bytes must be positive")
    if args.connections < 1 or (args.serial and args.connections != 1):
        parser.error("--connections must be positive and applies only to TCP")
    if args.stop_at_count and args.expect_bytes is None:
        parser.error("--stop-at-count requires --expect-bytes")
    monitor = Monitor(args.verify_pattern)
    failed = False
    try:
        if args.serial:
            import serial

            with serial.Serial(args.serial, args.baud, timeout=0.5) as port:
                # An idle USB port has no EOF. Wait for the next byte or cancellation.
                def serial_read(size):
                    while True:
                        chunk = port.read(min(size, max(1, port.in_waiting)))
                        if chunk:
                            return chunk

                receive(serial_read, monitor, args.interval, limit=args.expect_bytes)
        else:
            with socket.socket() as listener:
                listener.bind((args.bind, args.port))
                listener.listen(1)
                print(f"Listening on {args.bind}:{listener.getsockname()[1]}", file=sys.stderr, flush=True)
                for _ in range(args.connections):
                    peer, _address = listener.accept()
                    with peer:
                        try:
                            receive(peer.recv, monitor, args.interval,
                                    limit=args.expect_bytes if args.stop_at_count else None)
                        except (ConnectionError, FrameError) as error:
                            failed = True
                            print(str(error), file=sys.stderr)
                    if args.stop_at_count and monitor.report()["received"] >= args.expect_bytes:
                        break
    except KeyboardInterrupt:
        failed = True
        print("Reception interrupted", file=sys.stderr)
    except (OSError, FrameError, ImportError) as error:
        failed = True
        print(str(error), file=sys.stderr)
    report = monitor.report()
    print(json.dumps(report), flush=True)
    if args.expect_bytes is not None and report["received"] != args.expect_bytes:
        failed = True
    lost = any(s.lost for s in monitor.sources.values())
    return int(failed or bool(report["integrity_errors"]) or lost or report["received"] == 0)


if __name__ == "__main__":
    sys.exit(main())
