"""Forward binary standard output from the native master to the host listener."""

import argparse
import socket
import subprocess
import sys


def forward(command, host, port):
    with socket.create_connection((host, port), timeout=10) as connection:
        connection.settimeout(30)
        with subprocess.Popen(command, stdout=subprocess.PIPE) as process:
            try:
                while block := process.stdout.read(8192):
                    connection.sendall(block)
                connection.shutdown(socket.SHUT_WR)
                return process.wait()
            finally:
                process.stdout.close()
                if process.poll() is None:
                    process.kill()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("command", nargs=argparse.REMAINDER, help="-- followed by native demo command and arguments")
    args = parser.parse_args(argv)
    command = args.command
    if command[:1] == ["--"]:
        command = command[1:]
    if not command:
        parser.error("supply the native master command after --")
    try:
        return forward(command, args.host, args.port)
    except OSError as error:
        print(error, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
