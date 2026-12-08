# Run the OBC collector and follow its code

**Run `python scripts/build.py native` first.** It builds a working collector for your Windows PC and runs the tests. Then start the **receiver** in one terminal and the **relay** in another. The relay starts the simulated collector for you. You can complete this first run with every board unplugged.

The example below follows one input on one board. The input produces **128 bytes, then 528 bytes, then 127 bytes**. By the end you can account for all **783 bytes** in the FPGA model, in three scheduler decisions, and in the PC receiver.

[First run](#1-first-run-on-your-pc) · [Programs behind the commands](#2-what-starts-when-you-run-those-commands) · [Scheduler code](#3-read-the-scheduler-with-the-demo-running-in-your-head) · [Host decoding](#4-follow-the-528-byte-frame-into-python) · [Physical run](#5-run-the-same-scheduler-on-the-giga) · [Tests](#6-read-and-run-the-tests) · [Project documents](#7-project-documents)

## 1. First run on your PC

### Step 1 — build from the project folder

In VS Code open **Terminal → New Terminal**. Select PowerShell. This is **terminal A**. Paste these commands:

```powershell
Set-Location 'C:\Users\Rohit\OBC_Serial_Interface'
python --version
python scripts/build.py native
```

The first command changes the folder where PowerShell looks for the project. The second should show the installed Python version (the tested workstation uses 3.12.4). In the third, `python` starts the interpreter, `scripts/build.py` is the file it runs, and `native` asks for a program that runs on the PC. The script finds the installed CMake and compiler and places the executables under `build\`. A header such as `scheduler.h` gets compiled **into** those programs. Opening it in VS Code lets you read it; its instructions execute when a program calls them.

**Checkpoint.** Expect CTest to pass three executables and Python to report ten tests and `OK` for this revision. A Python test deliberately tries an impossible UART input rate. Its usage/error message followed by a passing suite is expected. If the build actually fails, fix the first compiler or missing-tool error before continuing. Confirm the demo exists with `Get-Item .\build\demo.exe`.

### Step 2 — start the receiver and leave it waiting

In **terminal A**, run:

```powershell
python -m host.receiver --verify-pattern sequence --expect-bytes 783 --interval 0
```

`-m host.receiver` tells Python to execute the module in `host/receiver.py` with its package imports available. `--verify-pattern sequence` asks it to reconstruct the expected contents and compare every data payload. `--expect-bytes 783` supplies an independent expected total. `--interval 0` requests a final report only. You should see **Listening on 127.0.0.1:9000**. The address means “this PC” and 9000 identifies the receiving service. The terminal waits here because it needs a sender.

### Step 3 — run the collector through the relay

Open **Terminal → New Terminal** a second time. This is **terminal B**. Run:

```powershell
Set-Location 'C:\Users\Rohit\OBC_Serial_Interface'
python -m host.relay -- .\build\demo.exe --slaves 1 --channels 1 --scenario showcase
```

The `--` ends the relay's options. Everything after it is the child program and its arguments. `--slaves 1 --channels 1` creates one virtual board with input 0 enabled. `showcase` selects the three known bursts. This scenario generates its own input. Both terminals should return to their prompts when the sender finishes and closes the connection. For another run, start terminal A's receiver again before rerunning terminal B.

| Where to look | Expected result | What it establishes |
|---|---|---|
| Terminal B, simulator summary | `cycles = 11`, `delivered = 783`, `residual_flushes = 1`, `lost = 0` | The scheduler finished its service cycles, including five final drain cycles. |
| Terminal A, receiver report | `received = 783`, `integrity_errors = 0`, `sources["0/0"].frames = 3` | Three complete data frames reached the PC decoder with the expected offsets and byte contents. |
| Terminal A, run `$LASTEXITCODE` immediately after the report | `0` | The receiver accepted the finite run, including its final count. |

Two numbers in this run can look surprising. Terminal B reports `peak_bytes = 528` because the virtual ring remembers its highest occupancy, including the instant before a read. Terminal A reports `peak_sampled_occupancy = 127` because the demo sends its telemetry **after** each cycle. The 528 bytes have already been collected when that measurement is sent. The 127-byte residual stays in the ring long enough to appear in telemetry. The model's `simulated_us = 375` measures simulated collection time. The receiver's `host_payload_Bps` uses your PC's elapsed time and varies from run to run.

If Python says it cannot find the module, run `Get-Location` in **that terminal** and check the folder. If the relay says “connection refused”, look for the listener in A. If port 9000 is occupied, add `--port 9001` to the receiver and insert `--port 9001` **before** the relay's `--`. If B shows binary characters, check that you launched the executable through the relay. Its standard output carries binary frames; its standard error carries the human-readable summary.

## 2. What starts when you run those commands

```text
Build time    PowerShell → Python build.py → CMake → compiler → build/demo.exe
Run time A    PowerShell → Python host.receiver → listening TCP socket
Run time B    PowerShell → Python host.relay → starts demo.exe
Inside demo   main → exercise<1> → virtual Arty → Scheduler<1> → Capture
Data path     Capture → demo's binary output → relay → TCP → Decoder → Monitor
```

A **process** is a running program. In step 3 there are three application processes: the receiver, the relay, and the C++ demo. A **function** is a named piece of work inside a process. Calls such as `poll()` and `service()` execute inside the demo. A **byte** holds eight bits. A **payload** is the source's actual bytes. A **frame** adds identification and checking information around a payload.

### The builder — how source files become programs

At the bottom of the build script, Python parses the command and calls `native()`, `arduino(args)`, or the dependency setup path inside `arduino()`. `ROOT` is calculated from the script's own location. `find()` checks PATH and then known installed locations. `run()` launches a child command from the project root with `check=True`, which makes a failed child stop the build. [scripts/build.py](scripts/build.py)

For `native`, the first CMake command reads the build description and prepares a build directory. The second runs the compiler and linker. Then `ctest` executes the C/C++ tests, and `unittest discover` finds Python tests whose filenames match `test_*.py`. On the project workstation the script adds the bundled compiler tools to the child process's PATH. Here are the four executable definitions CMake reads:

```cmake
add_executable(codec tests/codec.c)
add_executable(physical tests/physical.cpp)
add_executable(native tests/native.cpp)
add_executable(demo simulation/demo.cpp)
```

Read each line as “build the name on the left using the source on the right”. Thus `build/native.exe` runs **tests** and `build/demo.exe` runs **the demonstration**. CMake keeps assertions enabled in the release test build so checks inside `assert(...)` execute. [CMakeLists.txt](CMakeLists.txt)

### The receiver opens a door; the relay starts the producer

In `host/receiver.py`, `main()` parses the arguments, creates a `Monitor`, binds a socket to the address and port, calls `listen(1)`, and waits in `accept()`. After a connection arrives, it passes the peer's `recv` function to `receive()`. That function repeatedly requests up to 8192 bytes and gives each piece to a decoder. We will follow those bytes in section 4. [host/receiver.py](host/receiver.py)

In the other terminal the relay's `main()` separates its own arguments from the command after `--`. Then `forward()` connects to the waiting receiver and does this:

```python
with subprocess.Popen(command, stdout=subprocess.PIPE) as process:
    try:
        while block := process.stdout.read(8192):
            connection.sendall(block)
        connection.shutdown(socket.SHUT_WR)
        return process.wait()
```

`Popen` starts `demo.exe`. `stdout=PIPE` gives Python a stream from which to read the child's binary output. The `:=` both reads and assigns a block. `sendall(block)` forwards that block even when the socket accepts it in smaller pieces. End of child output exits the loop. `shutdown(SHUT_WR)` tells the receiver the sender has finished, which lets the receiver detect an incomplete final frame. `wait()` obtains the demo's exit status. [host/relay.py](host/relay.py)

### Inside demo.exe — how it creates an Arty in memory

Windows starts `main(argc, argv)` in `simulation/demo.cpp`. It parses option/value pairs, checks numeric limits, and selects `exercise<1>`, `exercise<2>` or `exercise<4>` according to the board count. The number inside angle brackets tells C++ how many board slots to reserve. On Windows it switches standard output to binary mode so a byte with value 10 passes through unchanged. For the showcase, `main` chooses six traffic cycles by default and enables the final drain. [simulation/demo.cpp](simulation/demo.cpp)

Inside `exercise<N>()`, each registry row gets an ID, wire address, chip-select pin, channel count and enabled flag. Three lines connect the objects:

```cpp
VirtualFpga<N> fpga(registry);
Capture sink(binary);
obc::Scheduler<N> scheduler(registry, fpga, sink, fpga);
```

The first object stores virtual queues and advances simulated time. The second accepts complete frames and writes them to the supplied output stream. The third is the actual scheduler. The same `fpga` is passed twice because it implements two interfaces: reading channel data and reporting the simulated time. For the showcase the workload injects the counts 128, 528 and 127 into channel 0 on successive cycles, calls `beginCycle()` and `scheduler.step()`, records diagnostics, and emits a telemetry frame each cycle. For rate-based workloads `arrivalRate()` supplies independent channel rates instead. At the end it checks **generated = delivered + still queued + lost**. [simulation/workload.h](simulation/workload.h)

To see individual cycle timings, start the receiver again. Repeat the terminal B command with `--trace build/showcase-cycles.csv` appended after `showcase`, using a fresh filename if you want to keep an earlier trace. Then run `Import-Csv build/showcase-cycles.csv | Format-Table` in B. Each row gives a cycle number, simulated end time, duration and largest channel growth in bytes. Match cycle 1 to the 528-byte read below.

A virtual Arty holds a `Ring` for each input. A ring is an array used as a queue whose indices wrap back to zero. In `Ring::generate()`, `head` is the position of the oldest unread byte, `occupancy` is the number waiting, and `tail` is where new bytes can be written:

```cpp
const uint32_t keep = static_cast<uint32_t>(std::min<uint64_t>(n, channelCapacity - occupancy));
uint32_t tail = (head + occupancy) % channelCapacity;
for (uint32_t i = 0; i < keep; ++i) {
    memory[tail] = obc_pattern_byte(slave, ch, generated + i);
    tail = (tail + 1) % channelCapacity;
```

With head 65,534 and two bytes waiting in a 65,536-byte ring, `(65534 + 2) % 65536` gives tail 0. Generation can continue at the beginning of the array. `keep` limits the writes to free space; `lost` counts excess arrivals. `Ring::consume()` handles a wrapped read with two copies: the portion from head to the array end and any remainder from index zero. It advances head and reduces occupancy by the requested size.

A simulated STATUS uses four wire bytes and reports the current occupancy. A READ accounts for six handshake bytes, advances time for the requested payload, and consumes that prefix. `advance()` generates arrivals on every active input throughout that elapsed time, carrying fractions into the next call so slow channels eventually produce a whole byte. `turnaround()` can advance time for a response-preparation wait. The default desktop traffic model assumes 2,250,000 wire bytes/s and zero additional wait. Its durations describe simulated time. [simulation/virtual_fpga.h](simulation/virtual_fpga.h)

## 3. Read the scheduler with the demo running in your head

Open [firmware/core/scheduler.h](firmware/core/scheduler.h) alongside this section. An Arty **channel** has a queue. **Occupancy** is the number of unread bytes currently in that queue. A **poll** asks for that count. A **snapshot** is the number the master saved when it polled. A **cycle** consists of a polling pass followed by service of the channels chosen by that pass. The samples are taken one after another; arrivals can continue between samples.

### Read the declarations before following the loops

| Name in the file | What it holds | Why the code needs it |
|---|---|---|
| `Slave` | Logical ID, wire address, CS pin, channel count, enabled flag | Tells the PC who produced data and tells the transport how to reach that board. |
| `Transport` | Operations `status()` and `read()` | Lets the same decisions drive a virtual Arty or a real SPI port. |
| `Clock` and `Sink` | A microsecond clock and a destination with `offer(frame)` | Measure a cycle and give the resulting bytes to another component. |
| `ChannelState` | Latest sample, selected count, unchanged-comparison count, validity flags, quarantine flag, byte offset | Keeps each channel's history independent even when several share one SPI cable. |
| `Frame` | Logical board ID, channel, cycle, offset, length and pointer to bytes | Identifies the payload without copying it just to call the sink. |
| `Diagnostics` | Request counts, cycle times, bytes read/accepted, residual flushes, errors, pressure and peaks | Lets a test distinguish “read from Arty” from “accepted for output”. |

`uint8_t`, `uint16_t`, `uint32_t` and `uint64_t` are unsigned whole-number types of known widths. A 16-bit unsigned number only reaches 65,535, so occupancy and selected length use 32 bits and can represent a completely full 65,536-byte channel. The underscore on a name such as `bus_` is the author's naming convention for a member of the scheduler object.

**Constructor.** `Scheduler<N>` copies the registry, checks each channel count is 1–4, and rejects duplicate logical IDs, wire addresses or CS pins. Its `state_` array has `N * 4` slots. The formula `i * channelsPerBoard + c` maps board **array index** `i` and channel number `c` to one slot. Board index 1, channel 2 maps to slot 6. That board could have logical ID 300; the logical ID is carried to the host and never used to index that array. A single `buffer_[channelCapacity]` reserves room for the largest read across all boards.

The constructor also builds `order_`. The default lists slots 0, 1, 2, … in registry order. An optional order must list each slot once. It changes the order in which selected channels are serviced. Polls always follow registry order. `valid()` lets setup reject a bad configuration; `stats()` exposes counters; `channel(board, ch)` bounds-checks access for telemetry and tests.

### First call to step() — take the snapshots

```cpp
bool step() {
    if (!valid_) return false;
    if (!active_) {
        start_ = clock_.micros64();
        poll();
        next_ = 0;
        active_ = true;
```

On the first call, `active_` is false, so the scheduler remembers the start time, runs **all** of `poll()`, sets the service cursor `next_` to zero and marks this cycle active. The start time is for diagnostics. There is no countdown that makes a channel eligible. During `poll()` the outer loop skips disabled boards. The inner loop visits each configured channel of the current board:

```cpp
ChannelState& ch = state_[i * channelsPerBoard + c];
uint32_t n = 0;
++stats_.statusRequests;
Result r = bus_.status(s, c, n);
ch.selected = 0;
ch.sampleValid = r == Result::ok && n <= channelCapacity;
```

`ChannelState& ch` is a reference: changes to `ch` update the stored entry. `n` starts at zero. `status(s, c, n)` returns a result code and writes the observed count into `n` through a reference argument. `ch.selected = 0` clears the old selection. If the result failed or the count exceeds capacity, the scheduler records an error, clears residual history and continues with the next channel. The old value of `sampled` can remain in memory after failure; `sampleValid` tells readers whether they can use it.

### The eight lines that decide how much to read

```cpp
const bool residual = n && n < serviceThreshold;
if (residual && ch.previousValid && ch.sampled == n) {
    if (ch.unchanged < unchangedLimit) ++ch.unchanged;
} else ch.unchanged = 0;
ch.sampled = n;
ch.previousValid = residual;
if (!ch.quarantined && (n >= serviceThreshold || ch.unchanged == unchangedLimit))
    ch.selected = n;
```

Read these expressions using the example value **127**:

1. `n && n < serviceThreshold` means “positive and below 128”. At zero there is nothing to read. At 128 the threshold is already met.
2. `ch.previousValid && ch.sampled == n` requires a previous valid *residual* of the same size. On the first observation of 127 there is no matching predecessor, so `unchanged` becomes zero.
3. On the next poll, if the count is still 127, `++ch.unchanged` adds one. The counter stops increasing at three. A change from 127 to another residual starts the comparisons over; a failed poll also breaks the chain.
4. Only **after** the comparison does `ch.sampled = n` store today's sample. Reversing those lines would compare a value with itself and incorrectly count changing data as unchanged.
5. If the channel is eligible and its reads are allowed, `ch.selected = n` saves the **whole** count. With 528, that assignment saves 528 immediately. With 127, it saves 127 on the third unchanged comparison. This assignment only records a decision. All remaining channels still receive their STATUS before the first READ starts.

The code also counts samples at or above 30% (first integer count 19,661) and 50% (32,768). Those checks only update diagnostics. The system requires occupancy below 50%, but the scheduler only observes a ring at poll time. A burst between polls or a blocked host can push the actual peak higher. The simulator's ring high-water counter makes this visible.

### Back in step() — visit the selected slots

```cpp
while (next_ < slots) {
    const size_t slot = order_[next_];
    ChannelState& ch = state_[slot];
    if (ch.selected && !service(slot, ch)) return false;
    ++next_;
```

`order_[next_]` picks the channel to consider. A zero `selected` skips it. Otherwise `service(slot, ch)` attempts to read and hand off its bytes. If service returns false, the function returns **before** incrementing `next_`. That one detail lets a later call resume the same slot. When every slot is finished, the code records the duration and longest cycle, increments `stats_.cycles`, clears `active_` and returns true. The next caller may start another poll immediately.

### Inside service() — follow 528 bytes through memory

```cpp
const Slave& s = registry_[slot / channelsPerBoard];
const uint8_t c = static_cast<uint8_t>(slot % channelsPerBoard);
if (!pending_) {
    ++stats_.readRequests;
    const Result r = bus_.read(s, c, buffer_, ch.selected);
    ch.previousValid = false;
    ch.unchanged = 0;
```

Division and remainder undo the slot calculation. For slot 6, `6 / 4` gives board index 1 and `6 % 4` gives channel 2. If `pending_` is false, the transport reads exactly `ch.selected` bytes into the shared RAM buffer. If an additional nine bytes arrive after a snapshot of 528, the request remains 528. Under the proposed slave contract the nine newer bytes stay in the ring for a later cycle. After the attempt the scheduler clears residual history so the next residual starts fresh.

On success it increases `committedBytes` and sets `pending_ = true`. A successful short read increments `residualFlushes`. A definite failure clears that selection and records an error; a fresh polling cycle can select the channel again. An **ambiguous** response means the slave may already have consumed data. The scheduler sets `quarantined`, keeps polling for information and suspends new READs for this channel. Reconcile both endpoints before restarting acquisition. Other channels can continue.

```cpp
Frame frame = {s.id, c, static_cast<uint32_t>(stats_.cycles), ch.offset, ch.selected, buffer_};
if (!sink_.offer(frame)) {
    ++stats_.backpressure;
    return false;
}
ch.offset += ch.selected;
stats_.deliveredBytes += ch.selected;
ch.selected = 0;
pending_ = false;
```

`frame.data` points to the bytes already read. On the GIGA, `offer()` returns true only after the outbox has taken its own copy. Only then does the channel offset advance, the delivered counter increase and the scheduler's buffer become reusable.

**What if the PC stops receiving?** Suppose channel A's 4,096 bytes are in the outbox, still being sent. The scheduler can read channel B's 528 bytes into its separate buffer. When B's `offer()` fails, `pending_` stays true, `next_` stays on B and `active_` stays true. The Arduino loop gets a chance to drain the outbox. The next `step()` skips the polling pass and skips the SPI read, then offers **the same 528 bytes at the same offset**. A second READ here could consume B's next payload by mistake. This is *backpressure*: a full downstream queue temporarily stops upstream progress. There are two bounded payload slots at the master; a long enough stall can still overflow an Arty.

### Match the decisions to the six showcase cycles

| Cycle carried in data frame | Bytes added before poll | Occupancy returned | Unchanged comparisons before service | Decision and next offset |
|---:|---:|---:|---:|---|
| 0 | 128 | 128 | 0 | Read 128 at offset 0. Next offset 128. |
| 1 | 528 | 528 | 0 | Read 528 at offset 128. Next offset 656. |
| 2 | 127 | 127 | 0 | Remember 127. Offset stays 656. |
| 3 | 0 | 127 | 1 | Wait. |
| 4 | 0 | 127 | 2 | Wait. |
| 5 | 0 | 127 | 3 | Read 127 at offset 656. Next offset 783. |

Cycles 6–10 drain the finite demonstration and find an empty ring. There were **11 STATUS requests and 3 READ requests**. At four handshake bytes per STATUS and six per READ, that is `11 × 4 + 3 × 6 = 62` bytes of SPI overhead in the model. With 783 payload bytes, the model accounts for 845 wire bytes. The receiver counts only the 783 payload bytes. The host protocol has its own headers and trailers.

**To inspect this in the editor:** In VS Code use **Ctrl+P** and open `firmware/core/scheduler.h`. Use **Ctrl+F** for `ch.selected = n;`, then for `bus_.read(s, c, buffer_, ch.selected)`, then for `ch.offset += ch.selected;`. Those are the three points where a sample becomes a decision, a decision becomes bytes in RAM, and the accepted bytes become part of the channel's output history.

## 4. Follow the 528-byte frame into Python

### How the sender labels the data

In the simulator, `Capture::offer()` checks each byte against the expected source pattern at `f.offset + i`, increments its mismatch counter if needed, and writes a frame. On the GIGA, the outbox uses the same serialization functions. The header is 24 bytes, followed by the payload and a 4-byte checksum. Here is the **entire header** for the second showcase data frame. Each pair of hex digits represents one byte.

```text
4F 42 43 31 | 01 | 00 | 00 00 | 00 00 02 10 | 00 00 00 01 | 00 00 00 00 00 00 00 80
   OBC1      data  ch0  board0     528 bytes       cycle 1          byte offset 128
```

`obc_frame_header()` writes each field at a fixed position. `obc_put_u32()` shifts a 32-bit value to put the highest byte first; `obc_put_u64()` writes two 32-bit halves. `obc_frame_trailer()` runs `obc_crc_update()` over header and payload in sequence, complements the result and writes it as four bytes. A CRC is a calculated check value: the receiver recomputes it and compares. `obc_telemetry_payload()` separately packs generated bytes, occupancy, cycle duration and lost bytes for a measurement frame. [common/frame.h](common/frame.h)

**Where do the test bytes come from?** `obc_pattern_byte()` builds repeating 16-byte records. The first eight bytes contain markers and the source identity, and the last eight encode the record number. `offset & 15` picks a byte within a record and `offset >> 4` picks the record number. At offset 128, these give byte 0 of record 8. For source 0/0 the next 16 bytes are:

```text
A5 5A 00 00 00 C3 3C E7  00 00 00 00 00 00 00 08
```

The Python function `expected(slave, channel, offset, length, pattern)` independently builds those bytes. `divmod(offset, 16)` gives the first record and a skip count. It constructs enough complete records and slices the requested range, so reads can start halfway through a record. The other two options produce a repeating byte ramp or a constant A5 byte. The PC can therefore check content as well as count. [host/pattern.py](host/pattern.py)

### Why receive() needs a decoder

TCP delivers an ordered stream. It can deliver half of a frame in one call and several frames in another. `Decoder.feed()` appends each piece to `self.pending`. The format `>4sBBHIIQ` tells Python to unpack, in order, four marker bytes, two one-byte fields, a two-byte board ID, two four-byte integers, and an eight-byte offset. The leading `>` selects high byte first. With fewer than 24 bytes the decoder waits. Once a header is available it checks the marker, kind, channel and size before deciding how much more it needs:

```python
end = start + HEADER.size + size
if len(self.pending) < end + CRC.size:
    break
if zlib.crc32(self.pending[start:end]) != CRC.unpack_from(self.pending, end)[0]:
    raise FrameError(f"CRC mismatch for source {slave}/{channel} at byte {offset}")
yield kind, slave, channel, cycle, offset, bytes(self.pending[start + HEADER.size : end])
start = end + CRC.size
```

For our 528-byte frame the decoder needs **556 bytes**. If its first piece contains 100 bytes, the header is readable, but 456 more bytes are needed. `break` keeps those first 100 for the next call. Once complete, `yield` hands one decoded frame to the caller. The loop then tries any remaining bytes. `finish()` raises a framing error if the connection ends partway through a frame.

`Monitor.accept()` keeps separate state for each `(slave, channel)` pair. For data, it compares the supplied offset to `state.next_offset`, calls `expected()` when pattern verification is enabled, counts the received bytes and moves the expected offset forward. A duplicate 528-byte frame at offset 128 after a successful one would encounter expected offset 656 and count a sequence error. For telemetry it unpacks measurements and returns without advancing payload offsets. `report()` aggregates the sources; `main()` sets a failing exit code for a count mismatch, corruption, reported loss, or an empty trial. A host CRC is calculated **after SPI collection**. A known source pattern also detects incorrect bytes that reached the master before that CRC was made. [host/receiver.py](host/receiver.py)

## 5. Run the same scheduler on the GIGA

```text
PC source.py → USB-to-UART adapter TX → Arty channel 0 RX → channel ring
                                                                │
                 GIGA sends STATUS / READ over SPI1 ──────────► Arty
                 GIGA receives count / payload over SPI1 ◄──────┘
                                   │
                            scheduler → outbox
                                          │
                Ethernet shield → TCP ────┤
                or GIGA USB serial ───────┴──► PC host.receiver
```

The Arty is an **FPGA**, a chip whose digital circuit is loaded from a bitstream. Its slave application receives incoming bytes and manages the channel queues. The GIGA is a **microcontroller board** running the compiled Arduino sketch on its M7 core. The PC can play both ends of the experiment using two independent programs. The source sends raw test bytes into the Arty. The receiver reads framed data coming back from the GIGA. In this run the **GIGA replaces the desktop demo and relay**.

### Before touching the signal wires

1. Obtain the pin report, connector orientation, bitstream and matching slave application for the **current** Arty build from the FPGA developer. Record the physical header and numbered contact for channel-0 RX, master-facing MOSI, MISO, SCK, active-low CS and GND. Ask how to select the input mode, set address 0, empty the channel queue and observe its receive count. The current Arty pin assignments are an external input to these instructions.
2. Confirm the application implements the P1 exchanges below, including response delay, full-buffer representation and when a successful read consumes bytes. Confirm the UART baud and format. The example uses **9600 baud, 8 data bits, no parity, 1 stop bit** (8N1). Substitute the actual baud at both ends. An FPGA bitstream alone is sufficient only if it includes the matching running application.
3. Gather one GIGA with a USB data cable, one Arty with its supported power/programming cable, a **3.3 V logic** USB-to-UART adapter, jumper wires and the PC. For Ethernet also get a compatible shield and an Ethernet cable. For USB forwarding the receiver connects directly to the GIGA's USB port.

### Build and load the collector

In PowerShell at the repository root, install the pinned Arduino packages on a new setup, install Python's serial-port library for the adapter, and compile the one-board profile:

```powershell
python scripts/build.py setup
python -m pip install pyserial==3.5
$profile = 'ethernet'
python scripts/build.py arduino --profile $profile --boards 1 --channels 1 --hz 1000000 --prepare-us 100
```

For USB forwarding, set `$profile = 'usb'` before the compile command. `setup` installs the board core and Ethernet library. `stage_giga()` copies the sketch and project headers into an Arduino-compatible build folder and rewrites the copies' include paths. `arduino(args)` passes the profile, board count, channel count, clock frequency and preparation wait to the compiler as definitions. Edit the originals under `firmware/` or `common/` when developing. The target binary is under `build/arduino/<profile>-1-1/`. [scripts/build.py](scripts/build.py)

Plug only the GIGA into the PC initially and identify its port. These commands use the system-wide IDE install. If the IDE is installed for your user, replace `$env:ProgramFiles` with `"$env:LOCALAPPDATA\Programs"` in the first line. An Arduino CLI on PATH also works (`$cli = 'arduino-cli'`).

```powershell
$cli = Join-Path $env:ProgramFiles 'Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe'
$fqbn = 'arduino:mbed_giga:giga:target_core=cm7,split=100_0'
& $cli board list
```

Compare the list with the GIGA unplugged and plugged in. Substitute its COM port below. Close the IDE Serial Monitor and any receiver using that port. Uploading replaces the application on the selected GIGA.

```powershell
$gigaPort = 'COM7'
$image = "build/arduino/$profile-1-1/giga.ino.bin"
Get-Item $image
& $cli upload --fqbn $fqbn --port $gigaPort --input-file $image build/sketches/giga
```

### Connect one Arty and send the first input

Power both boards down and unplug the adapter before wiring. Keep the boards separately powered through their supported inputs. Leave the adapter supply pins and the header power pins disconnected. Wire the confirmed Arty **connector contacts** using this table. A signal name printed in an FPGA report may describe a chip package pin. Use the board pin map to translate it to the contact you can actually plug into.

| From | To | What this wire does |
|---|---|---|
| GIGA GND and adapter GND | Arty GND | Gives the three devices the same reference voltage. |
| GIGA D13, SCK | Arty master-facing SCK input | GIGA generates clock pulses for both directions. |
| GIGA D11, MOSI (COPI) | Arty master-facing command input | GIGA sends requests and dummy bytes. |
| Arty master-facing MISO (CIPO) output | GIGA D12 | Arty returns its reply and payload. |
| GIGA D22 | Arty master-facing active-low select | A low level selects this physical board. |
| Adapter TX (3.3 V) | Arty channel-0 UART RX | Injects source data. Leave adapter RX unconnected for this one-way test. |

For Ethernet, check the shield schematic and seat its six-pin SPI connector. The collector expects the shield on the GIGA's default SPI bus, with D10 selecting Ethernet and D4 holding the SD card inactive. The FPGA uses the separate bus called `SPI1` by the Arduino core. A shield that also drives D11–D13 conflicts with this wiring. Use the USB profile while resolving that routing. [GIGA pinout](https://docs.arduino.cc/resources/pinouts/ABX00063-full-pinout.pdf) · [Arduino shield schematics and documentation](https://docs.arduino.cc/hardware/ethernet-shield-rev2/)

1. Check wire directions with the power off. Attach the Ethernet cable between shield and PC if using Ethernet. On a dedicated wired PC adapter, set manual IPv4 to `192.168.50.1` with mask `255.255.255.0` (prefix 24). The firmware assigns `192.168.50.2` to the GIGA. Verify the PC address with `ipconfig`.
2. Power and program the Arty with its matched release, select channel 0's UART mode and start with its queue empty. Keep the generator idle. Use the current release's programming and reset procedure.
3. **Terminal A, Ethernet.** Start the listener below, allow the inbound connection on the bench interface if needed, then start or reset the GIGA. **Terminal A, USB.** Power the GIGA, wait for its COM port to appear, then start the USB command instead. Use the GIGA's actual port. Leave this terminal open.

```powershell
# Ethernet profile
python -m host.receiver --bind 192.168.50.1 --port 9000 --verify-pattern sequence --expect-bytes 528 --stop-at-count

# USB profile (alternative)
python -m host.receiver --serial COM7 --baud 115200 --verify-pattern sequence --expect-bytes 528
```

4. Plug the UART adapter into the PC and identify its own COM port in Device Manager. **Terminal B**, from the project root, run the following with the confirmed UART settings. Here COM6 is the **adapter** and COM7 above is the **GIGA**.

```powershell
python -m emulator.source --uart COM6 --baud 9600 --slave 0 --channel 0 --pattern sequence --count 528 --burst 128 --rates 400
```

5. B should report `generated = 528`. A should finish with `received = 528`, `integrity_errors = 0` and all 528 bytes under `0/0`. Run `$LASTEXITCODE` in A and expect 0. At 400 bytes/s the source takes about 1.32 seconds of pacing. Polling runs throughout. **Several small frames are a valid physical result.** To demonstrate exactly one 528-byte READ, hold the GIGA collector in reset while the independent source fills the Arty, observe 528 queued on the Arty, stop the source, then release the GIGA. For USB, reopen the receiver when the GIGA port appears. Capture CS/SCK/MOSI/MISO and compare the exchange below. Reset source offsets and clear the queue at the beginning of each fresh trial.

### If the first hardware run stalls

| Observation | Where to look next |
|---|---|
| The receiver says it cannot bind. | Check `ipconfig` for the requested local IP and confirm another receiver is not already using port 9000. Use loopback for the desktop demo and the wired adapter for the Ethernet trial. |
| Terminal B reports 528 generated, but the Arty's receive count stays at zero. | Check the adapter COM port, TX-to-RX wire, common ground, selected input mode and baud. The generator's count tells you what it wrote to its output. The first independent observation is the Arty's input count. |
| The Arty holds bytes, but they never leave. | Observe D22 and D13 during STATUS. If CS and clock are present, decode the three MISO response bytes and compare the ACK, address and length with the wire table below. A returned count below 128 needs four equal observations including the first. |
| The analyzer shows a successful READ, but terminal A still waits. | Check which GIGA profile was loaded. For Ethernet, check link, PC address and listener. For USB, check the GIGA port and close Serial Monitor. A busy output can keep the scheduler waiting at `offer()`. |
| The PC receives 528 bytes but reports errors. | Read the per-source fields. A sequence error points to an unexpected offset. A pattern error with a good host CRC calls for checking source identity, starting offset, queue reset and the bytes returned by the Arty. |

### What the source generator actually sends

In the UART program `main()` parses the destination, source identity and pacing options. It checks that `10 × requested bytes/s ≤ baud` because an 8N1 byte needs ten serial bit periods. It opens either the selected serial port or a new binary file. Inside the loop:

```python
block = expected(args.slave, args.channel, sent, size, args.pattern)
start = time.monotonic()
if sink.write(block) != len(block):
    raise OSError("short output write")
sent += size
```

Here `sent` is also the offset for the next byte. With count 528 and burst 128 the generator produces 128, 128, 128, 128 and 16 bytes. Each write uses the next part of the pattern. In UART mode `flush()` waits for the queued write, then the program sleeps for the remainder of that burst's requested interval plus any `--gap-ms`. Comma-separated `--rates` rotate per burst. Omit `--count` on UART for continuous output. To inspect the input without hardware, use a fresh filename:

```powershell
python -m emulator.source --output build/example-528.bin --slave 0 --channel 0 --count 528
Format-Hex build/example-528.bin | Select-Object -First 3
```

The output file contains just the input payload. Exclusive creation protects an existing capture. The adapter sends those raw bytes into whichever physical input its TX wire reaches. The `--slave` and `--channel` options mark the test pattern so a wiring mix-up can be detected later. [emulator/source.py](emulator/source.py)

**Alternative external SPI input.** A second, separately programmed GIGA can play the OBC. Compile with `python scripts/build.py emulator`. Identify this **generator's own** COM port and upload `build/arduino/emulator/spi_source.ino.bin` using the earlier CLI syntax with `build/sketches/spi_source` as the final argument. Wire its default SPI header COPI and SCK, D10 select, and GND to the current Arty's **OBC input SPI** port. Select SPI input mode. Keep the generator held in reset until the collector and receiver are ready. The sketch sends as soon as its loop runs. Its defaults send 4096 total bytes, so set the receiver's expected count to 4096.

```cpp
for (uint32_t i = 0; i < count; ++i) {
    SPI.transfer(obc_pattern_byte(SOURCE_SLAVE, SOURCE_CHANNEL, generated++));
}
digitalWrite(SOURCE_CS, HIGH);
SPI.endTransaction();
```

Each clocked byte comes from the same C pattern function used in simulation. `generated++` supplies the current offset and then advances it. One CS assertion encloses one burst. `nextBurst` schedules the next one using alternating byte rates A/B, burst length and optional gap. Defaults are 128 bytes/burst, 4096 bytes/s and a 1 MHz clock. Changing this generator's rate changes incoming traffic. The master scheduler still makes decisions solely from occupancy. [emulator/spi_source/spi_source.ino](emulator/spi_source/spi_source.ino)

### What starts on the GIGA after reset

`config::boards` describes who is connected. With one board the row is `{0, 0, 22, OBC_CHANNELS, true}`. From left to right these are the host-visible logical ID, SPI wire address, GPIO select pin, number of inputs to poll and enabled flag. The same file supplies network addresses and defaults. [firmware/giga/config.h](firmware/giga/config.h)

The global declarations in the sketch connect the scheduler to its actual devices:

```cpp
BoardClock boardClock;
FpgaBus wire;
obc::CompactSpi fpga(wire);
obc::Outbox outbox;
obc::Scheduler<OBC_BOARDS> scheduler(config::boards, fpga, outbox, boardClock);
```

`BoardClock::micros64()` extends a wrapping 32-bit microsecond counter by remembering when its new value is smaller than the previous value. `FpgaBus` implements select, transfer, wait and release with Arduino calls. `setup()` runs once after reset. It checks the registry and CS pins, uses the red LED to signal an invalid configuration, drives selects high and starts SPI1. The USB build opens the serial interface. The Ethernet build deselects the SD card, sets the Ethernet CS, loads the static IP address and sets a connection timeout.

```cpp
void loop() {
    if (!configured) return;
    boardClock.micros64();
    pumpOutput();
    offerTelemetry();
    scheduler.step();
```

The Arduino runtime calls this function repeatedly. `pumpOutput()` sends bytes already queued. `offerTelemetry()` offers one channel's measurement when the outbox is free, rotating channels at intervals of at least 250 ms. The hardware can report the last sampled occupancy and cycle time. It places sentinel values in the generated/lost fields because P1 supplies neither counter. The host displays these as unknown. `scheduler.step()` then starts or resumes the polling/service work in section 3. The telemetry interval never sets the polling interval. [firmware/giga/giga.ino](firmware/giga/giga.ino)

### Put a logic analyzer beside the scheduler's 528-byte read

P1 is the protocol implemented by the master and its tests. Confirm the currently loaded slave's agreement before expecting these bytes on a bench. SPI uses 3.3 V signals, mode 0 (clock idle low, sample on rising edge), eight bits per byte and most-significant bit first **within a byte**. P1 sends the **low length byte first** across bytes. The two rules describe different levels. For 528 decimal, the 16-bit value is hex `0210` and the transmitted length bytes are `10 02`.

| Bits in first byte | Value and purpose |
|---|---|
| 7–6 | Opcode 00 STATUS, 01 READ, 10 reserved for future WRITE, 11 reserved. |
| 5–4 and 3–2 | Two bits of board wire address then two bits of channel. Each ranges from 0 through 3. |
| 1 and 0 | FULL and ACK. Requests clear ACK. A successful reply echoes the command and address fields and sets ACK. |

| Step for board 0, channel 0 | MOSI from GIGA (hex) | MISO from Arty (hex) | Meaning |
|---|---|---|---|
| 1. Select D22 low, send STATUS | `00` | Ignored | Ask how many bytes are available. |
| 2. Keep CS low, pause, then clock 3 bytes | `00 00 00` | `01 10 02` | STATUS acknowledged, 528 waiting. Release CS high. |
| 3. After all channels have been polled, select D22 low again | `40 10 02` | Ignored | READ exactly the saved 528. |
| 4. Keep CS low, pause, then clock 3 bytes | `00 00 00` | `41 10 02` | READ acknowledged for the same channel and length. |
| 5. Continue with CS low | 528 zero dummy bytes | 528 payload bytes in order | Each GIGA transfer generates clocks for one reply byte. Release CS high after the last byte. |

`obc_header()` shifts the opcode by six bits, the address by four and the channel by two, then combines them with the flags. `obc_read_request()` stores the length as two bytes. `obc_response()` checks the echoed fields and flags before returning a count. FULL set with two zero length bytes means 65,536. An acknowledged STATUS with FULL clear and zero length means empty. A canonical NACK echoes the fields with zero flags and zero length. Slave-side helpers `obc_decode_request()` and `obc_encode_response()` give the FPGA developer the matching request parser and response builder in C. [common/protocol.h](common/protocol.h)

```cpp
if (ack == 1 && returned == size) {
    for (uint32_t i = 0; i < size; ++i) dst[i] = wire.exchange(OBC_DUMMY);
    wire.release(slave.cs);
    return Result::ok;
```

`CompactSpi::response()` calls `prepare()` with CS held low. The one-board profile above waits 100 µs, a candidate value requiring measurement on the current image. Then it clocks the three response bytes. `read()` reaches the loop above only for an exact match. An invalid STATUS can be polled again. A READ NACK defers service. A malformed READ reply can leave the consumed count uncertain, so that channel is quarantined. The proposed slave keeps its real read pointer until the final payload byte and normal CS release, discarding an incomplete transfer. This must be verified on the Arty. A 256-byte transmit FIFO needs refilling during a 528-byte READ. At 20 MHz, 256 bytes last 102.4 µs. An ordinary SPI transfer has no per-byte signal saying that the FIFO ran dry. [firmware/spi/compact_spi.h](firmware/spi/compact_spi.h) · [P1 contract](docs/ICD.md)

### How a partial network write finishes

`Outbox::store()` rejects an offer when it already holds a frame. With space, it writes the 24-byte header, copies the payload, computes the checksum and records the total size. The copy lets the scheduler reuse its own receive buffer. `next()` points to the first unsent byte and `remaining()` returns `size_ - sent_`. If the first write of a 556-byte frame accepts 23 bytes, `advance(23)` leaves 533 to send. A subsequent call starts at byte 23. Once the full frame has been accepted locally the outbox is freed.

The Ethernet pump checks writable space and attempts up to 1024 bytes each time. USB attempts up to 64 with a nonblocking send. Neither limit splits a logical FPGA read. On a disconnected TCP link the pump waits for queued data and retries connections at most once per second. `newStream()` resets the outgoing position of any unfinished frame to zero so the new peer starts at a header. Reconnection can repeat bytes and there is no end-to-end acknowledgement of durable receipt. The PC checks source offsets and flags truncated frames. [firmware/network/outbox.h](firmware/network/outbox.h)

### Add one Arty at a time

First confirm on the current design that a deselected Arty electrically releases MISO (high impedance) even during startup/reset. Two boards driving different levels on that shared wire can damage outputs. Check the schematic/output enable and test each board in isolation before tying outputs together. Set distinct **slave-side** wire addresses using the current slave application's procedure.

| Boards now connected | Collector configuration for channel 0 on each board | New select and wire address | Expected total for 528 bytes per board |
|---|---|---|---:|
| 1 | `--boards 1 --channels 1` | D22 → board address 0 | 528 |
| 2 | `--boards 2 --channels 1` | D23 → board address 1 | 1056 |
| 3 | `--boards 4 --channels 1`, set the address-3 entry's final flag to `false` in config.h for this build | D24 → board address 2 | 1584 |
| 4 | `--boards 4 --channels 1`, restore the address-3 entry to `true` | D25 → board address 3 | 2112 |

At each stage, power off, add the new board's common ground and shared SCK/MOSI/MISO, and route **only its own CS** to its select input. Rebuild the selected profile, adjust the binary path to the board count, upload and start a fresh trial. Use a clean queue on each board and one labelled input per source. Start the receiver with the table's total and send 528 bytes on each adapter with `--slave 0`, `--slave 1`, and so on. Check the **individual** source rows for 528 bytes and zero errors as well as the total. A missing board paired with a duplicated source can give the right aggregate. To add input channels on an existing board, increase `--channels` up to four and give each input the matching channel number. A fifth board would require a new wire-address scheme, hardware routing and capacity review.

## 6. Read and run the tests

The first build already ran these. Run an individual one when investigating a specific question. These commands assume PowerShell is still in the project root.

| Command | What success looks like |
|---|---|
| `.\build\codec.exe .\tests\vectors.csv` | Prints that ten golden exchanges and invalid cases passed. |
| `.\build\physical.exe` | Returns to the prompt silently. Immediately run `$LASTEXITCODE` and expect 0. This uses a scripted bus on the PC. |
| `.\build\native.exe` | Prints a report for each simulated workload and a final arbitration/fault/stress pass message. |
| `python -m unittest discover -s tests -p "test_host.py" -v` | Lists ten named Python tests ending in `OK`. |

**How can both developers check the same SPI bytes?** Each row in the vectors CSV gives a command, wire address, channel, decimal count and two expected hex strings. These are fixed reference examples. The C program opens the CSV path from its command line, parses the hex into bytes, and calls the production codec. Here is one comparison from the loop:

```c
CHECK(memcmp(expected,actual,len)==0 && obc_response(op,a,c,reply,&count)==1 && count==n);
```

The left side checks the exact request bytes. The right side decodes the reply and checks the resulting count. The test also decodes a request as the slave would, rejects the wrong board address, rebuilds the reply and checks malformed/full-length cases. Either developer can feed the same CSV to a different implementation. [tests/codec.c](tests/codec.c) · [tests/vectors.csv](tests/vectors.csv)

**How can a PC test a physical SPI driver?** The test replaces the electrical wires with a C++ object called `Script`. Its `exchange(value)` records the outgoing byte and returns the next byte from a preloaded list. For wire address 2 and channel 3, it supplies this STATUS reply:

```cpp
wire.miso = {0xff,0x2d,0x10,0x02};
uint32_t count = 0;
assert(transport.status(slave,3,count)==obc::Result::ok && count==528);
assert((wire.mosi==std::vector<uint8_t>{0x2c,0,0,0}) && wire.waitAfter==1);
```

The first byte is ignored while the master is transmitting the command. The next three bytes say “STATUS, address 2, channel 3, ACK, length 528”. The test inspects the four bytes the GIGA would have sent and the position at which it waited. It also exercises a READ, a length mismatch, a NACK, a full 65,536-byte READ, CS release, and outbox partial writes and restart. It cannot measure real pin voltage, response delay or FIFO timing. [tests/physical.cpp](tests/physical.cpp)

**How do we know the scheduler resumes safely?** The native suite uses `Recorder`, a sink that can refuse a frame. It validates each accepted byte at its source offset. In `pressure()`, channel 0 initially contains 4096 bytes and channel 1 contains 528. The test deliberately refuses the first output:

```cpp
sink.reject = true;
CHECK(!s.step());
CHECK(s.stats().committedBytes == 4096 && s.stats().readRequests == 1);
CHECK(s.stats().statusRequests == 4 && s.stats().cycles == 0);
```

Those assertions establish that the poll pass finished, one SPI read succeeded, and the overall cycle is still open. Ten more bytes arrive at channel 1 while blocked. After the sink accepts frames, channel 1 delivers its original 528 and retains the ten newer bytes. Other functions in the same file isolate different mistakes:

| Function | What it arranges and checks |
|---|---|
| `boundaries()` | Starts empty. Injects 128, 528, 1024, 4096, 65,535 and 65,536 bytes and checks exact delivered sizes and wire accounting. |
| `residuals()` | Changes a small count, invalidates a poll and repeats 127. Verifies the counter restarts and needs three fresh equal comparisons. |
| `snapshot()` | Logs STATUS and READ calls for enabled/disabled rows with a reversed service order. Verifies all observations come first and rejects duplicate configuration. |
| `faults()` | Simulates missing hardware, interrupted/invalid reads, FIFO underflow, ambiguous consumption and overflow. Checks the remaining bytes and which channel can continue. |
| `concurrentArrivals()` | Delivers bytes while virtual SPI is busy. Shows a channel crossing 50% between polls even when all sampled counts passed the limit check. |
| `traffic<N>()` | Runs whole configurations, checks overhead against request counts and compares loss, peaks and sequence errors. The deliberate overload case must exhibit loss to pass. |

`main()` runs those functions and the one-, two- and four-board workloads. These include 500-cycle finite tests, 100,000 cycles of changing rates, and the showcase you ran in section 1. [tests/native.cpp](tests/native.cpp)

**How do we know the Python receiver handles a real stream?** The host tests exercise ten behaviors. One group checks known pattern records and unaligned slices, split/combined frames, CRC and truncation, and invalid fields. Another feeds duplicates, reordered offsets and already-corrupted source data, then checks how the monitor counts errors. Other tests cover physical unknown telemetry versus measured simulation counts, expected-file generation and the UART speed limit. The final network cases launch real processes for TCP loopback, reconnect after truncation and the compiled showcase sent through the relay. The finite showcase checks the **receiver's** report independently of the simulator's own counters. [tests/test_host.py](tests/test_host.py)

**What runs automatically on GitHub?** The workflow defines two jobs. The desktop job runs the same native build and Python tests on Linux. The GIGA job installs the Arduino tools and compiles Ethernet and USB collector profiles plus the separate SPI generator sketch. A local build writes tools, binaries and caches to directories excluded from Git by the ignore rules. [.github/workflows/master-firmware.yml](.github/workflows/master-firmware.yml) · [.gitignore](.gitignore)

## 7. Project documents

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

### Bench and code vocabulary

| Term | Meaning in this project |
|---|---|
| OBC, channel, source | The on-board computer produces bytes. A channel is one independent Arty input. The host identifies a source by board ID and channel number, e.g. `0/0`. |
| Firmware, sketch, bitstream, ELF | Firmware is code deployed to a board. The Arduino sketch is the GIGA program. The Arty bitstream configures its digital circuits. An ELF holds the program for its embedded processor when that design uses one. |
| Build, compile, link, upload | Building creates a runnable image. Compilation translates source, linking combines compiled pieces, and uploading installs the image on the selected board. |
| Header, function, class, interface | A C/C++ header supplies code or declarations used during compilation. A function performs a named operation. A class groups state with operations. An interface describes operations that different classes implement. |
| SPI, SCK, MOSI/COPI, MISO/CIPO, CS | A clocked bus. SCK supplies timing. MOSI carries controller output. MISO carries controller input. CS selects one peripheral. |
| UART, TX, RX, baud, COM | UART uses transmit and receive lines and an agreed bit timing. TX sends, RX receives. Baud counts symbols per second. Windows assigns serial interfaces names such as COM6. |
| FPGA, GPIO, high impedance | The FPGA implements configurable digital logic. A GPIO is a programmable pin. A high-impedance output releases a shared line so the selected device can drive it. |
| Ring, FIFO, occupancy, snapshot | A ring wraps array indices. A FIFO returns oldest data first. Occupancy is the current unread byte count. A snapshot is the count saved by a poll for this cycle. |
| ACK, NACK, opcode, dummy byte | A positive acknowledgement accepts a command. A negative acknowledgement refuses it. The opcode selects the operation. A dummy byte lets the controller generate reply clocks. |
| Offset, frame, payload, CRC, telemetry | Offset counts earlier bytes for one source. A frame groups header, payload and checksum. CRC checks the framed bytes. Telemetry frames carry measurements. |
| Ethernet, TCP, socket, port | Ethernet is the physical network link here. TCP carries an ordered byte stream. A socket is the program's endpoint. TCP port 9000 selects the receiving service on the PC. |
| Hex, bit, byte, KiB, KB/s, MHz, µs | Hex writes one byte as two digits from 00 to FF. Eight bits make a byte. One KiB is 1024 bytes. One KB/s here is 1000 bytes/s. One MHz is a million clock cycles per second. One µs is a millionth of a second. |
| Backpressure, quarantine | Backpressure means the next stage cannot take more bytes yet. Quarantine suspends further reads from one channel after a result that makes its read pointer uncertain. |
