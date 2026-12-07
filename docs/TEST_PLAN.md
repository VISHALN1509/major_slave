# Verification plan

Run python scripts/build.py native for C/C++ and Python suites. Native binaries retain assertions in release builds. codec reads tests/vectors.csv and checks both ends of P1 in C. physical drives the production CompactSpi adapter with predetermined reply bytes and checks CS release, preparation, read length, response mismatch, NACK and queued-byte restart. These are desktop wire-adapter tests.

native runs all-empty, 127/128, 528, 1024, 4096, 65535 and 65536 byte snapshots, residual resets, disabled and unavailable boards, invalid status, exception-free transport outcomes, safe retry, ambiguous completion, FIFO underflow injection, wraparound, overflow, independent arrivals, sink pressure and ordering. Byte conservation and independent source content checks run throughout. A seeded stress workload changes rates every 17 cycles for 100,000 cycles. Timing includes every modeled request/response byte. One test adds a 100 µs preparation interval to the 1 MHz bus, advancing ingress during idle SCK.

The showcase integration test launches the real C++ executable, streams its output over a TCP loopback socket, and checks the independent Python decoder and source pattern. Host tests also exercise arbitrary fragmentation, coalescing, reconnect, malformed framing, missing tails, duplicate and reordered frames. The simulator's virtual transport and the physical byte adapter are verified separately.

For reproducible traffic summaries run build/native.exe. For per-cycle CSV use the native demo's --trace option with a new output filename. The demo adds five drain cycles for a finite presentation. Regression traffic rows stop at the requested cycle and include queued residual data. Full JSON results are in SIL_RESULTS.json.

## Hardware acceptance record

Record board revisions, bitstream and application hashes, confirmed pin map, signed ICD revision, master commit, selected clock/wait, source rates, shield, frame counts and host verdict. Exercise empty, non-palindromic and full occupancy, wrong address, rejected and interrupted READ, dummy clocks, FIFO boundary lengths, sustained independent arrivals and peer disconnect. Measure CS release, bus exclusivity, high impedance, response setup, refill latency, peak ring occupancy and cycle duration at each clock step. Document maximum inter-byte gaps under interrupt load and repeat with the actual Ethernet host paused. Clock timing, MISO and high-water checks require analyzer or FPGA-side instrumentation. A status poll alone cannot establish an interval peak.

Repeat Plan A with two then four physical boards only after verifying deselection on each board. For a supported envelope use measured loss/sequence counters, generated versus received bytes, ring high water below 32,768 and a declared traffic/duration profile. Record overload separately. Guide review, jointly approved protocol and physical results remain release gates.
