# Scalable FPGA serial interface for satellite OBC validation

The Arduino GIGA R1 WiFi master polls FPGA ring buffers, collects each selected channel's complete snapshot, and forwards per-source frames to a PC. The same scheduler runs on the M7 and in the native FPGA simulator. Start with the single-channel presentation in [the demo guide](docs/DEMO_GUIDE.md). The [status](PROJECT_STATUS.md) and [test results](docs/TEST_RESULTS.md) identify the verified software and outstanding hardware work.

## Build and test

Run these commands from the clone root. Use Python 3.12, CMake 3.24+ and a C/C++11 compiler. On the project Windows machine the script discovers the installed Xilinx 2025.1 MinGW, Ninja and CMake without a global PATH change. Linux uses the CMake and compiler on PATH. On another Windows installation, use CMake with a configured Visual Studio build environment.

```powershell
python scripts/build.py native
python scripts/build.py setup
python scripts/build.py arduino --profile ethernet --boards 1 --channels 1
python scripts/build.py arduino --profile usb --boards 1 --channels 4
python scripts/build.py arduino --profile ethernet --boards 4 --channels 4
python scripts/build.py emulator
```

Run setup once to install the official Arduino Mbed OS GIGA core 4.6.0 and Arduino Ethernet 2.0.2. Use Arduino CLI 1.6.0 on PATH or its bundled Arduino IDE installation. For a custom sketchbook, set OBC_ETHERNET_LIB to the Ethernet 2.0.2 library directory. Target discovery returned arduino:mbed_giga:giga. The build selects target_core=cm7 and split=100_0. The script stages sketch headers below build/ for Arduino's discovery step. Generated target images are under build/arduino/PROFILE/. Builds compile only. Confirm the FPGA handoff and guide review before hardware use.

The desktop product build/demo.exe (build/demo on Linux) emits binary frames to stdout and a JSON timing summary to stderr. Use the TCP relay in the demo guide to preserve binary output on Windows. The physical profile defaults to one channel, CS D22, 1 MHz and a provisional 100 µs preparation interval. Set --channels 4 to enable all inputs, --boards 2 or 4 for additional boards, and --hz / --prepare-us for qualified timing. The Ethernet profile assumes a WIZnet-compatible shield using the six-pin SPI connector.

## Source map

| Location | Responsibility |
|---|---|
| common/ | C-compatible compact SPI codec and host framing |
| firmware/core/ | Registry validation, channel state, arbitration, read staging and diagnostics |
| firmware/spi/, firmware/network/ | Physical transaction adapter and bounded framed output |
| firmware/giga/ | Pin/configuration profile, SPI hardware, USB/TCP output and main loop |
| simulation/, emulator/, host/ | Virtual FPGA, traffic source and host monitoring |
| tests/, scripts/, docs/ | Automated verification, build entry point and engineering evidence |
| MASTER/, SLAVE/ | Existing teammate-owned Vivado assets, retained at their original paths |

Use the [compatibility assessment](docs/COMPATIBILITY.md), [draft ICD](docs/ICD.md), [requirements](docs/REQUIREMENTS.md) and [wiring worksheet](docs/PIN_MAPPING.md) together during guide review.
