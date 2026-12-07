# Open integration issues

| Issue | Evidence and closure |
|---|---|
| Slave handoff | The assessed data BRAM is 8 KiB. The application, BSP, FIFO service logic and ring pointers are absent. Obtain identified XSA, bitstream, software, map, active constraints and matching hardware from Vishal |
| Clock crossing and unselected MISO | The baseline external SPI clock and output enable need FPGA review. Measure release on deselection/reset before joining output lines. See COMPATIBILITY.md |
| Response preparation and long reads | The 100 µs wait is provisional. At 20 MHz a 256-byte FIFO lasts 102.4 µs. Verify refill, actual handling of early CS and independent ingress for the longest read |
| Congestion | At four boards, polling consumes 64 bytes per cycle. READ overhead adds 6 bytes per selected channel. At 2.2 MB/s only 50 kB/s remains under the 2.25 MB/s analytical assumption before explicit command overhead or additional stalls. One long READ can violate another ring's headroom even below the average link rate |
| Occupancy limit | For a ring at q bytes and ingress r B/s, available wait time before the 50% limit is (32768-q)/r seconds. With q=16000 and r=700000 the window is about 24 ms. A 65,536-byte READ alone occupies about 29.1 ms at the analytical rate. An initially near-full ring, a network stall or a concentrated burst can violate the limit |
| Slow sources | Small steady increments reset residual comparisons. The cycle convention provides no fixed wall-clock latency. Near-empty polling can create many tiny residual frames |
| Ethernet and USB | WIZnet chip, shield routing, socket send latency under failure, USB CDC flow control, disconnect behaviour and achievable rate remain bench tests. A physical master reset loses buffered frames and restarts byte offsets. Finite verification uses independent expected counts |
| Throughput measurement | Software timings omit SPI library per-byte overhead, MicroBlaze ISR latency, CRC CPU time and network transfer delays unless separately modeled. Ethernet driver calls may occupy the loop while the controller completes transmission |
