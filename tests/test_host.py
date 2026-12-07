import io
import json
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

from emulator.source import main as generate
from host.pattern import expected
from host.receiver import Decoder, FrameError, Monitor, receive
from host.relay import forward


def packet(payload, *, offset=0, kind=1, slave=1, channel=2, cycle=5):
    header = struct.pack(">4sBBHIIQ", b"OBC1", kind, channel, slave, len(payload), cycle, offset)
    body = header + payload
    return body + struct.pack(">I", zlib.crc32(body))


class HostTests(unittest.TestCase):
    def test_known_records_and_unaligned_ranges(self):
        first = bytes.fromhex("a55a000102c33ce70000000000000000")
        second = bytes.fromhex("a55a000102c33ce70000000000000001")
        self.assertEqual(expected(1, 2, 0, 32), first + second)
        self.assertEqual(expected(1, 2, 15, 3), (first + second)[15:18])
        self.assertEqual(expected(0, 0, 255, 3, "ramp"), bytes([255, 0, 1]))
        self.assertEqual(expected(0, 0, 123, 3, "constant"), b"\xa5" * 3)

    def test_fragmented_and_coalesced_full_size_frames(self):
        a, b = expected(1, 2, 0, 13), expected(1, 2, 13, 65536)
        stream = packet(a) + packet(b, offset=13)
        for stride in (1, 23, 24, 8192, len(stream)):
            decoder, monitor = Decoder(), Monitor("sequence")
            for pos in range(0, len(stream), stride):
                for frame in decoder.feed(stream[pos : pos + stride]):
                    monitor.accept(*frame)
            decoder.finish()
            report = monitor.report()
            self.assertEqual((report["received"], report["integrity_errors"]), (65549, 0))

    def test_crc_header_payload_trailer_and_truncation(self):
        source = packet(b"x" * 128)
        for i in (0, 12, 40, len(source) - 1):
            broken = bytearray(source)
            broken[i] ^= 0x80
            with self.assertRaises(FrameError):
                list(Decoder().feed(broken))
        for cut in (1, 24, len(source) - 1):
            monitor = Monitor()
            with self.assertRaises(FrameError):
                receive(io.BytesIO(source[:cut]).read, monitor)
            self.assertEqual(monitor.framing_errors, 1)

    def test_malformed_length_and_source(self):
        for size, kind, channel in ((65537, 1, 0), (0, 1, 0), (12, 2, 0), (1, 3, 0), (1, 1, 4)):
            with self.assertRaises(FrameError):
                list(Decoder().feed(struct.pack(">4sBBHIIQ", b"OBC1", kind, channel, 0, size, 0, 0)))

    def test_duplicate_reordered_and_corrupt_source_before_crc(self):
        a = packet(expected(1, 2, 0, 16))
        b = packet(expected(1, 2, 16, 16), offset=16)
        corrupted_source = packet(b"x" * 16, offset=16)
        monitor = Monitor("sequence")
        receive(io.BytesIO(b + a + a + corrupted_source).read, monitor)
        self.assertEqual(monitor.sources[1, 2].sequence_errors, 3)
        self.assertEqual(monitor.sources[1, 2].pattern_errors, 1)

    def test_physical_unknown_and_software_telemetry(self):
        monitor = Monitor()
        def telemetry(generated, occupancy, cycle_us, lost):
            return packet(struct.pack(">QIIQ", generated, occupancy, cycle_us, lost), kind=2)
        receive(io.BytesIO(telemetry(100, 30, 71, 0) + telemetry(150, 4, 61, 2)).read, monitor)
        state = monitor.sources[1, 2]
        self.assertEqual((state.generated, state.lost, state.peak_sampled_occupancy,
                          state.longest_reported_cycle_us), (150, 2, 30, 71))
        receive(io.BytesIO(telemetry(2**64 - 1, 2**32 - 1, 2**32 - 1, 2**64 - 1)).read, monitor)
        self.assertIsNone(state.generated)
        self.assertIsNone(state.occupancy)
        with self.assertRaises(FrameError):
            receive(io.BytesIO(telemetry(42, 65537, 12, 0)).read, monitor)

    def test_expected_file_and_uart_bandwidth_guard(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "expected.bin"
            self.assertEqual(generate(["--output", str(path), "--count", "528", "--burst", "37"]), 0)
            self.assertEqual(path.read_bytes(), expected(0, 0, 0, 528))
        with self.assertRaises(SystemExit):
            generate(["--uart", "invalid-port", "--baud", "9600", "--rates", "961"])

    def test_real_loopback_cli(self):
        payload = expected(1, 2, 0, 528)
        encoded = packet(payload).hex()
        receiver = subprocess.Popen([sys.executable, "-m", "host.receiver", "--port", "0",
                                     "--verify-pattern", "sequence", "--expect-bytes", "528"],
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            address = receiver.stderr.readline().strip()
            self.assertTrue(address.startswith("Listening on "), address)
            port = int(address.rsplit(":", 1)[1])
            writer = [sys.executable, "-c", f"import sys; sys.stdout.buffer.write(bytes.fromhex('{encoded}'))"]
            self.assertEqual(forward(writer, "127.0.0.1", port), 0)
            out, err = receiver.communicate(timeout=10)
            self.assertEqual(receiver.returncode, 0, err)
            self.assertEqual(json.loads(out)["received"], 528)
            self.assertEqual(json.loads(out)["integrity_errors"], 0)
        finally:
            if receiver.poll() is None:
                receiver.kill()
                receiver.wait()
            receiver.stdout.close()
            receiver.stderr.close()

    def test_reconnect_after_truncation(self):
        receiver = subprocess.Popen([sys.executable, "-m", "host.receiver", "--port", "0",
                                     "--connections", "2", "--expect-bytes", "32", "--interval", "0"],
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            port = int(receiver.stderr.readline().strip().rsplit(":", 1)[1])
            first, second = packet(bytes(16)), packet(bytes(16), offset=16)
            for stream in (first + second[:12], second):
                with socket.create_connection(("127.0.0.1", port), timeout=5) as connection:
                    connection.sendall(stream)
            out, err = receiver.communicate(timeout=10)
            self.assertEqual(receiver.returncode, 1, err)
            result = json.loads(out)
            self.assertEqual(result["received"], 32)
            self.assertEqual(result["framing_errors"], 1)
            self.assertEqual(result["sources"]["1/2"]["sequence_errors"], 0)
        finally:
            if receiver.poll() is None:
                receiver.kill()
            receiver.communicate()

    def test_native_presentation_over_tcp(self):
        binary = Path("build") / ("demo.exe" if sys.platform == "win32" else "demo")
        if not binary.is_file():
            self.skipTest("build the native demo to run the compiled integration test")
        receiver = subprocess.Popen([sys.executable, "-m", "host.receiver", "--port", "0",
                                     "--verify-pattern", "sequence", "--expect-bytes", "783", "--interval", "0"],
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            port = int(receiver.stderr.readline().strip().rsplit(":", 1)[1])
            self.assertEqual(forward([str(binary), "--channels", "1", "--scenario", "showcase"],
                                     "127.0.0.1", port), 0)
            out, err = receiver.communicate(timeout=10)
            self.assertEqual(receiver.returncode, 0, err)
            result = json.loads(out)
            self.assertEqual((result["received"], result["integrity_errors"]), (783, 0))
            source = result["sources"]["0/0"]
            self.assertEqual((source["generated"], source["frames"], source["lost"]), (783, 3, 0))
        finally:
            if receiver.poll() is None:
                receiver.kill()
            receiver.communicate()


if __name__ == "__main__":
    unittest.main()
