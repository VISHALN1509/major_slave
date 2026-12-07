# Single-slave presentation

## Plan C — executable desktop demonstration

After `python scripts/build.py native`, run the first command in one terminal and the second in another. Both use local loopback. On Linux replace build/demo.exe with build/demo.

```powershell
python -m host.receiver --verify-pattern sequence --expect-bytes 783 --interval 0
python -m host.relay -- build/demo.exe --slaves 1 --channels 1 --scenario showcase --trace build/showcase.csv
```

The native master polls one virtual channel. Source 0/0 receives successive bursts of 128, 528 and 127 bytes. Expect three application data frames, 783 verified bytes, one residual flush and zero integrity errors. The 528-byte snapshot is one logical READ. The final 127-byte burst remains until its third unchanged comparison. The native sender prints simulated timing to stderr. The receiver reports host time and source counters. For sixteen channels, use --slaves 4 --channels 4 --cycles 500 --scenario skew, start a fresh receiver, and omit --expect-bytes or supply an independently established count.

The physical FPGA portion of Plan C is a separate trial. Use a matched application and known external burst. Show the FPGA's generated/received count, ring occupancy and retrieved bytes via its debug path. Label internal pattern injection separately if that is the available path. No physical FPGA observation is recorded in this repository's desktop results.

## Plan A — GIGA and Ethernet

1. Identify the actual shield, bitstream and application. Review the placed I/O map, FPGA clock crossing and signed-off ICD with Vishal. Determine real ring capacity. Set all CS lines idle high and check common ground and 3.3 V. Use the [pin map](PIN_MAPPING.md).
2. Configure the dedicated host interface to 192.168.50.1/24. The default master is 192.168.50.2. Compile `python scripts/build.py arduino --profile ethernet --boards 1 --channels 1`. Load the approved image through the identified GIGA M7 programming port.
3. Start `python -m host.receiver --bind 192.168.50.1 --verify-pattern sequence --expect-bytes 4096 --stop-at-count`. Start acquisition with offsets reset, then enable the external source on OBC input 0. The example generator sends 4096 bytes. Set the source ID/channel to 0/0.
4. Capture empty STATUS and a known READ at 1 MHz. Verify one selected slave, 1+3 and 3+3+N byte counts, preparation delay, length order and oldest-byte-first delivery. Test 127, 128, 528 and sizes crossing FIFO boundaries with controlled bursts and a source-side count. Proceed to four input channels only after one-channel integrity agrees.
5. Save the analyzer trace, source settings, firmware/image hashes, receiver JSON, occupancy peaks and measured throughput. Acceptance requires the intended byte count and contents, source and offsets, no unexpected drops or duplicates, and occupancy below 32,768 throughout the qualified run. Record any lower capacity limit on the actual image.

## Plan B — GIGA and USB

Build the USB profile with `python scripts/build.py arduino --profile usb --channels 1`. Run `python -m host.receiver --serial COM7 --verify-pattern sequence --expect-bytes 4096` with the actual CDC port. USB access needs pyserial 3.5. Use the same FPGA, source, offsets, logic analyzer checks and acceptance criteria as Plan A. Keep debug text off the binary CDC stream.

Generator selections and the record format are in [the host and emulator guide](HOST.md). If no second SPI-capable MCU is available, use an external 3.3 V UART source at the baud configured in the actual FPGA image. A target GIGA compile establishes API compatibility for the SPI generator; availability of that additional board remains open.
