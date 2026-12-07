"""Create expected bytes or send paced OBC bursts to a USB-to-UART adapter."""

import argparse
import itertools
import json
import sys
import time

from host.pattern import expected


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--output", help="create a new expected binary payload file")
    target.add_argument("--uart", help="3.3 V USB-to-UART serial port (requires pyserial)")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--slave", type=int, default=0)
    parser.add_argument("--channel", type=int, default=0)
    parser.add_argument("--count", type=int, help="total bytes; UART runs continuously when omitted")
    parser.add_argument("--pattern", choices=["sequence", "ramp", "constant"], default="sequence")
    parser.add_argument("--burst", type=int, default=128)
    parser.add_argument("--gap-ms", type=float, default=0, help="additional quiet time after each UART burst")
    parser.add_argument("--rates", default="4096", help="comma-separated decimal B/s targets, rotate per UART burst")
    args = parser.parse_args(argv)
    try:
        rates = [int(item) for item in args.rates.split(",")]
    except ValueError:
        parser.error("--rates requires comma-separated integers")
    if not 1 <= args.burst <= 65536 or min(rates) <= 0 or args.gap_ms < 0:
        parser.error("expected positive rates, a 1..65536 byte burst, and a nonnegative gap")
    if not 0 <= args.slave <= 65535 or not 0 <= args.channel <= 3:
        parser.error("source address out of range")
    if (args.count is None and args.output) or (args.count is not None and args.count <= 0):
        parser.error("a positive byte count is required for expected files and finite UART runs")
    if args.uart and (args.baud <= 0 or max(rates) * 10 > args.baud):
        parser.error("requested 8N1 byte rate exceeds UART baud / 10")
    sent = 0
    try:
        if args.uart:
            import serial

            sink = serial.Serial(args.uart, args.baud, write_timeout=5)
        else:
            sink = open(args.output, "xb")
        with sink:
            for rate in itertools.cycle(rates):
                size = args.burst if args.count is None else min(args.count - sent, args.burst)
                if size == 0:
                    break
                block = expected(args.slave, args.channel, sent, size, args.pattern)
                start = time.monotonic()
                if sink.write(block) != len(block):
                    raise OSError("short output write")
                sent += size
                if args.uart:
                    sink.flush()
                    time.sleep(max(0.0, size / rate - (time.monotonic() - start)) + args.gap_ms / 1000)
    except KeyboardInterrupt:
        print("Generator stopped", file=sys.stderr)
    except (OSError, ImportError) as error:
        print(str(error), file=sys.stderr)
        return 1
    print(json.dumps({"slave": args.slave, "channel": args.channel, "generated": sent, "pattern": args.pattern}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
