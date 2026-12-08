# How the GIGA collects data from the Artys

If an Arty reports **528 bytes waiting**, the GIGA first finishes asking every enabled channel how many bytes it has. Then it returns to that Arty and requests **exactly 528 bytes**. If the Arty reports **127 bytes**, the GIGA gives the small transfer time to grow. Four consecutive reports of 127 produce three unchanged comparisons, which trigger a read of all 127 bytes. The code that makes both decisions is [firmware/core/scheduler.h](firmware/core/scheduler.h).

## 1. The journey of a byte

```mermaid
flowchart LR
    Source["OBC or test generator"] -->|"Input bytes over UART or SPI"| Arty["Arty FPGA: a separate queue for each input"]
    Giga["GIGA: scheduler on the M7 core"] -->|"SPI STATUS and READ commands"| Arty
    Arty -->|"Counts and payload on the same SPI bus"| Giga
    Giga -->|"Frame with source ID, channel and byte offset"| Outbox["GIGA output buffer"]
    Outbox -->|"Ethernet shield and TCP, or USB serial"| PC["PC: reconstruct frames and verify bytes"]
```

An **OBC** is an on-board computer. For a bench test, a generator stands in for it and sends bytes whose contents the PC can predict. An Arty is an FPGA board. The intended slave application collects incoming bytes independently on each **channel** (one input stream) and keeps them in arrival order. **Occupancy** is the count of unread bytes. A **snapshot** is one such count saved at poll time. Different channels are polled in sequence, so their snapshots can have different timestamps.

The GIGA controls the collection bus. Even when an Arty is sending data back, the GIGA selects the board and supplies each clock pulse. After collection the GIGA puts the bytes in a **frame**, an envelope with the information the PC needs to identify and check them. The software demonstration replaces the Arty and the wire timing with a model. It runs the same scheduler as the GIGA. [System architecture](docs/ARCHITECTURE.md) · [Verification results](docs/TEST_RESULTS.md)

## 2. How to connect one board

**Use the pinout for the image actually programmed on your Arty.** Get its master-facing SPI connector pin numbers, channel-0 input, address setting, logic voltage and input mode from the slave developer. The table below identifies the **signals** to ask for. The Arduino firmware defines the GIGA pins. The P1 wire protocol is a proposal awaiting agreement with the physical slave. [Master configuration](firmware/giga/config.h) · [P1 interface](docs/ICD.md)

| With power off, connect | To the verified Arty signal | Purpose |
|---|---|---|
| GIGA GND | Arty GND | Common voltage reference for the 3.3 V signals |
| GIGA D11 (MOSI/COPI) | Master-facing SPI data **input** | GIGA sends commands and dummy bytes |
| GIGA D12 (MISO/CIPO) | Master-facing SPI data **output** | Selected Arty returns its status and payload |
| GIGA D13 (SCK) | Master-facing SPI clock **input** | GIGA supplies the clock |
| GIGA D22 (CS) | First Arty's master-facing **select** | Low selects board address 0 |

1. **Connect the source separately.** For the UART trial, connect a 3.3 V USB-to-UART adapter's TX to the Arty's confirmed channel-0 RX, and GND to GND. Leave the adapter's supply pin disconnected and power each board by its supported input. Set the source baud rate to the slave application's verified setting. An external SPI generator can instead drive the Arty's OBC-facing SPI input.
2. **Connect the host.** For the Ethernet profile, use a compatible shield on the GIGA's separate six-pin SPI header, with D10 selecting Ethernet and D4 reserved for the SD slot. Connect the shield to the PC's wired network. The default GIGA address is `192.168.50.2`; it connects to a receiver at `192.168.50.1`, TCP port `9000`. The USB profile sends the same frames over the GIGA's USB-C data cable.
3. **Start small.** Load a matching slave application at address 0. Build the GIGA for one board and one channel, start the host receiver, then start the source from byte offset zero. The master initially requests 1 MHz, SPI Mode 0, most significant bit first, and a provisional 100 µs wait for each reply. For a 528-byte source trial, check source `0/0`, 528 received, and zero sequence and pattern errors. Slow UART arrival can spread those 528 bytes across several reads. To observe one full 528-byte READ, preload the empty Arty ring while the GIGA is held in reset, stop the source, then release the GIGA.
4. **Add boards by configuration.** The next selects are D23, D24 and D25 for addresses 1, 2 and 3. All boards share the clock and data wires. Verify each board releases MISO when deselected before joining their outputs. Each enabled channel receives its own scheduler state. The build tool supports 1, 2 and 4 board slots; a three-board trial uses four slots with the last disabled.

The full bench instructions include upload commands, receiver and generator commands, expected wire bytes, and pass/fail checks for each additional board. Reconcile any example Arty connector numbers there with the current image. [Connection and test procedure](CONNECTING.md)

## 3. Read the scheduler in execution order

Open [scheduler.h](firmware/core/scheduler.h) next to this section. Search for `Scheduler(`, `bool step()`, `void poll()` and `bool service(` in that order. A **cycle** begins with one polling pass and ends after its selected channels have been handled. A call to `step()` may finish a cycle or pause partway through it.

### Construction — who is connected?

The GIGA creates `Scheduler<OBC_BOARDS> scheduler(config::boards, fpga, outbox, boardClock)`. In C++, the value in angle brackets is known at compile time. For four board slots the scheduler reserves sixteen channel-state entries. It also reserves **one** 65,536-byte receive buffer shared by all reads. Each board's registry entry contains its logical ID for the PC, address on the SPI wire, CS pin, configured channel count and enabled flag.

The constructor copies the registry and checks for duplicate logical IDs, wire addresses or CS pins, channel counts outside 1–4, and invalid service orders. A service order is a list containing each slot exactly once. The default visits boards in registry order and channels in ascending order. To see the indexing, board **index** 1, channel 2 has slot `1 * 4 + 2 = 6`. A board's index is its array position; its logical ID is the value written into the host frame. [Constructor and registry](firmware/core/scheduler.h) · [GIGA setup](firmware/giga/giga.ino)

Three objects make the scheduling logic portable:

| Object supplied to the scheduler | What the scheduler asks it to do | On the GIGA |
|---|---|---|
| `Transport` | `status()` obtains a count; `read()` copies the requested bytes into a destination buffer. | `CompactSpi` formats P1 commands and uses the physical SPI bus. |
| `Sink` | `offer(frame)` asks whether the next component can take this payload now. | `Outbox` copies an accepted frame into bounded output storage. |
| `Clock` | `micros64()` supplies time in microseconds for cycle measurements. | `BoardClock` extends the hardware time counter across wraparound. |

### `step()` — start a cycle or resume one

The Arduino `loop()` attempts to send queued output, offers periodic telemetry (measurements), and calls `scheduler.step()`. On a fresh cycle, `active_` is false. The scheduler records the start time, runs `poll()` to completion, sets `next_ = 0` and marks the cycle active. It then walks `order_`, skipping slots whose selected count is zero.

When a selected slot finishes, `next_` advances. When a sink is busy, `step()` returns false with the current position intact. The Arduino loop can send some output, then call `step()` again. When the last slot finishes, the scheduler records the cycle duration, updates the longest observed duration, increments the cycle count, clears `active_` and returns true. The next loop can poll again immediately. An invalid configuration also makes `step()` return false; the GIGA checks `valid()` at startup. The response-preparation delay belongs to an individual SPI command. There is no scheduling timer between cycles.

### `poll()` — what gets selected?

The outer loop visits each enabled board. The inner loop visits channels `0` through `s.channels - 1`. For each channel it calls `bus_.status(s, c, n)`, clears the prior selection, checks the reply, and updates that channel's `ChannelState`. It can mark a selection immediately, but **no payload transfer starts until all these loops finish**.

| Current STATUS result | Change to this channel | READ in this cycle |
|---|---|---|
| Failed reply, or count above 65,536 | Mark sample invalid, record error, clear comparison history. | None |
| 0 bytes | Save the empty sample and clear residual history. | None |
| 1–127 bytes | Compare with the previous valid residual sample. Equal increments `unchanged` up to 3. A first or changed value starts at 0. | Entire count once `unchanged == 3` |
| 128–65,536 bytes | Save the sample, clear residual history and set `selected = n`. | Entire count |

A quarantined channel still gets polled, but it cannot be selected for a read. Occupancy warnings are independent of selection. A sample of 19,661 bytes first crosses 30% of the 65,536-byte capacity. A sample of 32,768 reaches the 50% limit. These counters do not change the order or the read size. The scheduler sees occupancy only at polling instants; a physical ring can peak between samples.

### `service()` — when do bytes change hands?

1. The scheduler converts the slot back to a board and channel. If it has no payload waiting for the sink (`pending_ == false`), it calls `bus_.read(s, c, buffer_, ch.selected)`. A snapshot of 528 always asks for 528. Bytes arriving while that request is served belong to a later snapshot.
2. After the attempt, it clears the residual comparison history. On success it adds the size to `committedBytes`, counts a residual flush if the size was below 128, and sets `pending_ = true`. On a definite failure it records the error, clears the selection and proceeds to the next slot. On `Result::ambiguous` it also quarantines the channel because the slave may have consumed data. There is no automatic replay. Reconcile the endpoints and restart the acquisition before reading from that source again.
3. It constructs a lightweight `Frame` containing the logical board ID, channel, cycle number, byte offset, length and a pointer to `buffer_`. It calls `sink_.offer(frame)`. On acceptance the GIGA's outbox owns a copy. The scheduler advances the channel's offset, increases `deliveredBytes`, clears the selection and releases its receive slot.
4. If the outbox refuses the frame, the scheduler increments `backpressure` and returns to the caller with `pending_`, `selected` and `next_` intact. The next `step()` **offers the same buffered bytes again**. Reading the Arty a second time here could skip data. Once the sink accepts, the scheduler can service the remaining channels from the original poll.

For example, suppose channel 0 has 4,096 bytes and channel 1 has 528. The outbox accepts channel 0, then is still sending it when the scheduler reads channel 1. The GIGA now holds **two distinct payloads**: 4,096 bytes in the outbox and 528 in the scheduler buffer. At this instant `committedBytes` has increased by 4,624 and `deliveredBytes` by 4,096. After the outbox accepts the 528 bytes, the counters agree. Only the receiver can confirm how many reached the PC. [Outbox implementation](firmware/network/outbox.h) · [Backpressure regression](tests/native.cpp)

### Follow the actual demo, cycle by cycle

The `showcase` workload injects three bursts into board 0, channel 0. Cycle numbers and offsets start at zero. The table shows `unchanged` **after comparing the sample, before service resets it**.

| Cycle | New bytes | STATUS snapshot | Unchanged comparisons | What reaches the sink |
|---:|---:|---:|---:|---|
| 0 | 128 | 128 | 0 | 128-byte frame, offset 0 |
| 1 | 528 | 528 | 0 | 528-byte frame, offset 128 |
| 2 | 127 | 127 | 0 | First observation of this residual |
| 3 | 0 | 127 | 1 | Wait |
| 4 | 0 | 127 | 2 | Wait |
| 5 | 0 | 127 | 3 | 127-byte frame, offset 656 |
| 6–10 | 0 | 0 | 0 | Five final drain cycles, no further payload |

On cycle 1 the simulated transport answers a logical STATUS/READ pair. With an agreed P1 physical slave, the equivalent STATUS request on MOSI is `00` and the reply on MISO is `01 10 02`. The READ request is `40 10 02`. The GIGA expects `41 10 02` followed by 528 bytes. The length bytes are low byte first: hexadecimal `0210` equals decimal 528. CS goes high between STATUS and READ and stays low throughout the READ header and payload. The PC ultimately sees 783 payload bytes in three frames. [SPI adapter](firmware/spi/compact_spi.h) · [Workload](simulation/workload.h)

**Try it on Windows.** From the repository root, run `python scripts/build.py native`. Then open two PowerShell terminals in that same directory. Start the receiver first.

```powershell
# Terminal 1
python -m host.receiver --verify-pattern sequence --expect-bytes 783 --interval 0
```

```powershell
# Terminal 2
python -m host.relay -- build/demo.exe --slaves 1 --channels 1 --scenario showcase
```

Look for `received = 783`, `integrity_errors = 0` and three data frames for `0/0` in the receiver's JSON. To study a different code path, open `residuals()` in the native tests for a counter reset, `snapshot()` for poll-before-read and a different service order, `pressure()` for a refused frame, and `faults()` for an ambiguous read. [Scheduler tests](tests/native.cpp)

## 4. Where each file fits

### Firmware and shared code

| File | What it does and how |
|---|---|
| [firmware/giga/config.h](firmware/giga/config.h) | Turns the chosen build profile into a registry of boards, channels and CS pins. Also supplies SPI timing and the host network endpoint. |
| [firmware/giga/giga.ino](firmware/giga/giga.ino) | Creates the scheduler and its real adapters. `setup()` validates pins and starts SPI and the host link. `loop()` pumps partial writes, offers telemetry, then steps the scheduler. |
| [firmware/core/scheduler.h](firmware/core/scheduler.h) | Keeps selection, comparison history, offset and quarantine state separately for each channel. Polls and services through interfaces so identical code runs on the PC and the M7. |
| [firmware/spi/compact_spi.h](firmware/spi/compact_spi.h) | Selects one board, shifts out the request, pauses for preparation, clocks dummy bytes, validates the reply and reads the exact payload. An uncertain READ result is reported to the scheduler. |
| [common/protocol.h](common/protocol.h) | Packs command, address, channel and flags into one byte. Encodes and checks lengths at either end. A FULL flag plus zero length bytes represents exactly 65,536. |
| [firmware/network/outbox.h](firmware/network/outbox.h) | Copies one accepted payload into a framed send buffer. Tracks the next unsent byte so a partial write can continue on the next loop. |
| [common/frame.h](common/frame.h) | Serializes a 24-byte host header, payload and 4-byte CRC integrity trailer. Defines telemetry fields and the indexed source pattern. The CRC covers bytes from framing on the GIGA onward. |

### Generating and receiving bytes

| File | What it does and how |
|---|---|
| [emulator/source.py](emulator/source.py) | Generates known source records and sends them in paced bursts through a UART adapter, or writes them to an expected-data file. |
| [emulator/spi_source/spi_source.ino](emulator/spi_source/spi_source.ino) | A separate microcontroller selects an Arty input and clocks out indexed source bytes. Burst length, gap, rate and total count control the trial. |
| [host/pattern.py](host/pattern.py) | Computes the expected bytes for any logical board, channel, starting offset and length. This lets the PC check data even when a read splits a record. |
| [host/receiver.py](host/receiver.py) | Buffers partial TCP or USB input until a complete frame arrives. Checks header, length, CRC, offset and optional source pattern, then reports counts and errors per channel. |
| [host/relay.py](host/relay.py) | Starts the native demo as a subprocess and forwards its binary standard output through a TCP socket so the real receiver can verify it. |

### Simulation, verification and builds

| File | What it does and how |
|---|---|
| [simulation/virtual_fpga.h](simulation/virtual_fpga.h) | Supplies a simulated transport and clock. Advances independent ring buffers during transactions and counts arrivals dropped when a ring is full. Can inject communication faults. |
| [simulation/workload.h](simulation/workload.h) | Defines traffic rates and bursts, runs them through the scheduler, verifies source patterns and checks that generated bytes equal delivered, queued and lost bytes combined. |
| [simulation/demo.cpp](simulation/demo.cpp) | Parses board count, channels and workload options, selects the matching scheduler instance and sends binary frames to standard output and timing results to standard error. |
| [tests/native.cpp](tests/native.cpp) | Builds controlled queues and sink failures, then asserts the exact scheduling order, read sizes and state transitions. Also runs multi-board traffic and overload cases. |
| [tests/physical.cpp](tests/physical.cpp) | Supplies scripted reply bytes to the production SPI adapter and checks chip selects, dummy clocks, malformed replies and full-size reads. Exercises outbox restart after a partial write. |
| [tests/codec.c](tests/codec.c) | Compiles the shared protocol as C and compares both request and response operations with independent expected bytes. |
| [tests/vectors.csv](tests/vectors.csv) | Gives concrete request/reply hex values for chosen addresses, channels and lengths. Both endpoint developers can use the same examples. |
| [tests/test_host.py](tests/test_host.py) | Feeds the decoder split, combined, corrupted and out-of-order frames. Tests reconnect handling and the compiled showcase over an actual loopback TCP socket. |
| [scripts/build.py](scripts/build.py) | Locates tools, stages shared headers for Arduino, passes board/profile settings to the compiler, or builds native targets and runs CTest and Python tests. |
| [CMakeLists.txt](CMakeLists.txt) | Defines the C/C++ desktop binaries, enables assertions in the test build and registers the three native test executables. |
| [.github/workflows/master-firmware.yml](.github/workflows/master-firmware.yml) | Runs the same desktop tests and GIGA builds in GitHub Actions so changes are checked on another machine. |
| [.gitignore](.gitignore) | Keeps local tool, build and Python cache files out of version control. |

### Guides and engineering records

| File | When to open it |
|---|---|
| [README.md](README.md) | Start a build or find the main project entry points. |
| [WALKTHROUGH.md](WALKTHROUGH.md) | Follow a byte from input to host and relate the observed result to a scheduler decision. |
| [CONNECTING.md](CONNECTING.md) | Carry out a bench trial, configure the PC and add boards one at a time using the current slave handoff. |
| [PROJECT_STATUS.md](PROJECT_STATUS.md) | Find verified checkpoints and the outstanding hardware dependencies. |
| [PLANS.md](PLANS.md) | Find each implementation phase and its acceptance criterion. |
| [AGENTS.md](AGENTS.md) | Check the collaboration, verification and branch rules before changing the project. |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Trace data ownership between scheduler, transport and outbox. |
| [docs/ICD.md](docs/ICD.md) | Review proposed P1 bit fields, CS boundaries, full-buffer encoding and transaction recovery with the slave developer. |
| [docs/HOST.md](docs/HOST.md) | Decode the PC frame field by field or reproduce the source record pattern. |
| [docs/PIN_MAPPING.md](docs/PIN_MAPPING.md) | Find the reference wiring worksheet and reconcile it with the currently programmed hardware. |
| [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) | Find the historical handoff comparison and questions for the next slave revision. |
| [docs/DEMO_GUIDE.md](docs/DEMO_GUIDE.md) | Run the Ethernet, USB or desktop presentation profile. |
| [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) | Trace a requirement ID to its test or pending physical observation. |
| [docs/DECISIONS.md](docs/DECISIONS.md) | Understand why the design uses separate SPI buses, bounded buffers and per-source offsets. |
| [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) | Identify the conditions where timing, congestion or recovery can break an operating assumption. |
| [docs/TEST_PLAN.md](docs/TEST_PLAN.md) | Reproduce the software checks or collect the measurements needed for hardware acceptance. |
| [docs/TEST_RESULTS.md](docs/TEST_RESULTS.md) | Read actual target memory usage and measured software results with their test conditions. |
| [docs/SIL_RESULTS.json](docs/SIL_RESULTS.json) | Inspect the simulated cycle durations, peaks, loss and throughput for each recorded workload. |
| [docs/CHANGELOG.md](docs/CHANGELOG.md) | See what was introduced at each master-firmware milestone. |
