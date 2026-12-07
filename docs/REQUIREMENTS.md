# Requirements and verification

Guide-confirmed behaviour governs the scheduler. The two endpoint developers must approve the wire proposal before hardware qualification. Each row identifies the verification artifact or the pending bench observation.

| ID | Acceptance criterion | Verification |
|---|---|---|
| CFG-01 | One, two or four boards share one scheduler, with distinct logical IDs, addresses, selects, enabled states and per-board channel counts | tests/native.cpp registry, traffic and disabled-board cases |
| CFG-02 | Reject duplicate mappings, invalid channel counts and invalid service permutations. The compact codec represents four wire addresses | native registry and C codec tests |
| SCH-01 | Poll every enabled channel before any read, then finish the selected set in sequential order by default | snapshot ordering and pressure tests |
| SCH-02 | For occupancy at least 128, request the exact snapshot through 65,536. Concurrent arrivals wait for a later cycle | boundary and concurrent-arrival tests |
| SCH-03 | Flush smaller positive occupancy after three equal comparisons (four observations). Reset on size change, failed observation, zero or service | residuals test |
| SCH-04 | Start the next cycle without a fixed interval, rate input or service quota. Support replaceable order | review scheduler.step, loop and simulated cycles |
| OCC-01 | Warn at 19,661 bytes and flag a violation at 32,768. Traffic within the qualified envelope must stay below 32,768, including between status samples | virtual ring peaks under nominal and overload traffic, HIL ingress traces pending |
| SPI-01 | 3.3 V active-low CS, only one selected device, Mode 0/MSB-first at initial 1 MHz. Aim for 20 MHz with qualified turnaround and FIFO service | scripted wire test, placed report and analyzer sweep pending |
| SPI-02 | Support 1+3 byte STATUS, 3+3+N READ, strict echoes and lengths, empty/full distinction. Keep WRITE reserved | C golden vectors and physical adapter tests, joint ICD approval pending |
| SPI-03 | Preserve ordering and prevent automatic replay after ambiguous consumption, continue servicing independent channels | fault and quarantine tests, physical abort/commit traces pending |
| BUF-01 | Reserve enough master memory for a full READ before consuming. Bound send buffering and preserve pending bytes under backpressure | outbox partial write/restart tests, scheduler pressure test and target link reports |
| NET-01 | Per-source application frames carry version, length, offset and integrity check. Decode fragmented/coalesced TCP, detect corruption, reordered, duplicate and truncated data | tests/test_host.py and loopback demo |
| NET-02 | TCP and USB profiles use the same arbitration. Ethernet and collection use separate SPI peripherals on compatible shields | M7 profile builds, pin review, shield identity and bench qualification pending |
| EMU-01 | Generate deterministic indexed data, bursts and variable rates from external SPI or UART. Provide independent expected bytes | emulator target build, Python file/pattern tests and external reception trial |
| DIAG-01 | Report cycle time, peak and growth, protocol overhead, throughput, source counts, loss, sequence and communication errors. Distinguish observed and unavailable fields | SIL results and host telemetry tests |
| FPGA-01 | Four independently receiving channels, 64 KiB per ring, 256 KiB data storage. Report overflow and maintain acquisition throughout master reads | compatibility assessment; updated XSA, map, concurrent ingress and overflow tests pending |
| FPGA-02 | 100 MHz AXI and external SPI reference, SPI 0–3 for inputs and 4 for master, 256-entry FIFO. UART 0–3 input target 1 Mbps, debug UART4 at 115200. Switches, LEDs and no slave scheduler/timer | cited FPGA comparison, updated BSP/registers and pin-level capture pending |
| VER-01 | Verify empty, threshold, residual, faults, wraparound, unavailable boards, 500 cycles and extended variable loads in reproducible software builds | CTest, Python regression and traffic report |
| DEMO-01 | Show an externally injected source at the host with exact count and verified bytes, using one physical slave first | Plans A/B acceptance sheet. Plan C labels simulated and physical observations separately |
| CM-01 | Preserve FPGA projects, commit reviewed master files and verify remote feature-branch hash | staged diff and git ls-remote at each checkpoint |
