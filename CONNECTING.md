# Connect one Arty to the GIGA, prove it works, then add the others

**First bench goal:** Send exactly **528 known bytes** into channel 0 of one Arty. Let the GIGA collect them over SPI. Show that the PC received **528 bytes from source `0/0` with zero integrity errors**. Then repeat with boards 2, 3 and 4, keeping the first board working at each step.

```text
                         FIRST PHYSICAL TEST
PC running emulator.source
  │ USB cable
  ▼
3.3 V USB-to-UART adapter ── TX + ground ──► Arty A7-100T, input channel 0
                                               │ stores incoming bytes in order
                                               │
Arduino GIGA R1 WiFi ◄──── return data (MISO) ──┤ Arty master-facing port
                     ──── command (MOSI), ────►│
                          clock and select
  │
  ├── Ethernet shield + Ethernet cable ──► PC running host.receiver
  └── alternatively, GIGA USB data cable ► PC running host.receiver
```

The same PC can run the source and receiver in two terminals. **UART is the test input into the Arty. SPI is the connection between the GIGA and every Arty.** The GIGA supplies the clock and chooses which board may answer. “Source 0/0” means board address 0, channel 0. The first physical board is numbered 0 in software.

## 1. Gather the parts and identify the FPGA image

| Put on the bench | What it is for |
|---|---|
| One Arduino GIGA R1 WiFi and a USB-C **data** cable | Runs the collector and provides its programming connection. |
| One Digilent Arty A7-100T and its USB programming/data cable | Holds the FPGA design and the MicroBlaze processor program that answers the GIGA. |
| One USB-to-UART adapter with **3.3 V TX logic** | Sends the known input pattern. A 5 V TTL output or an RS-232 cable is unsuitable. Check the actual TX voltage specification. |
| Short jumper leads, labels and a meter | Connect the signals and check continuity with power removed. |
| A logic analyzer with 3.3 V-compatible inputs and at least four channels | Shows the SPI transaction. A scope or meter with weak bias also helps verify MISO release before adding boards. |
| For Ethernet: compatible WIZnet shield, network cable and PC Ethernet interface | The documented profile assumes Ethernet Shield Rev2-style routing. USB forwarding is an alternative if the shield is unavailable. |

**Get these details from Vishal before connecting FPGA signal wires.** The tracked hardware export alone cannot run the test. The repository has a MicroBlaze boot-loop executable but lacks the matching P1 slave application. The tracked export has 8 KiB of data memory in total. The four 64 KiB channel rings are a design target. [Compatibility assessment](docs/COMPATIBILITY.md)

1. Obtain the working bitstream (`.bit`, the FPGA circuit), matching application (`.elf`, the MicroBlaze program) or a combined image, and the pin report for exactly that build. Write their revision or hashes in the bench notes. If a working image is already loaded, record its identity and how to restore it before reprogramming.
2. Have Vishal identify the **master-facing SPI port**, the **channel-0 UART input**, the **switch position** for that input, the actual ring capacity and the UART settings. The baseline UART is **9600 baud, 8 data bits, no parity**. Use the 8N1 source command below only when one stop bit is confirmed. The intended 1 Mbps input and 115200 debug console belong to a later design.
3. Confirm board 1 is set to **wire address 0** in the slave application. Confirm that the slave implements P1 STATUS and READ, sends length low byte first, can prepare the reply within the configured wait, and can receive data while answering a read. Ask how to clear its rings, see its receive count and recognize that the application is running. [P1 interface](docs/ICD.md)
4. Have the FPGA developer confirm the design accepts **SCK generated externally by the GIGA**. The tracked SPI configuration has a clock-synchronization constraint. Reducing the GIGA clock to 1 MHz alone does not resolve that design question.
5. If this handoff or the GIGA is missing, run the desktop demonstration in section 2 now. Once the slave application is available, you can also test its UART input independently: keep the GIGA disconnected, send a small known burst using section 7, and inspect the Arty's receive count and ring in its debugger. Clear the ring before the combined test.

## 2. Prove the PC tools work before wiring

1. On Windows, open PowerShell in VS Code with **Terminal → New Terminal**. Enter the following in each new terminal so commands run from the project folder.

   ```powershell
   Set-Location 'C:\Users\Rohit\OBC_Serial_Interface'
   ```

2. Build and test the desktop program. Install the Python serial driver for the physical UART source and USB fallback.

   ```powershell
   python scripts/build.py native
   python -m pip install pyserial==3.5
   ```

3. In terminal A start the receiver. Leave it running. In terminal B start the simulated collector.

   **Terminal A**

   ```powershell
   python -m host.receiver --verify-pattern sequence --expect-bytes 783 --interval 0
   ```

   **Terminal B**

   ```powershell
   python -m host.relay -- build/demo.exe --slaves 1 --channels 1 --scenario showcase
   ```

4. Look for `received: 783` and `integrity_errors: 0` in the receiver's JSON output. The simulator supplies bursts of 128, 528 and 127 bytes. The last burst flushes after three consecutive unchanged comparisons. This verifies the desktop scheduler, TCP path and receiver. The physical trial below uses separate evidence.

## 3. Prepare the GIGA with the other boards disconnected

1. Connect just the GIGA's USB-C data port to the PC. Find the Arduino CLI bundled with Arduino IDE and list the boards. Keep these variables in the same PowerShell window for later uploads.

   ```powershell
   $cli = 'C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe'
   $fqbn = 'arduino:mbed_giga:giga:target_core=cm7,split=100_0'
   & $cli board list
   ```

2. Identify the GIGA's COM port by unplugging and reconnecting this board and comparing the lists. Record it. In the example below, **replace COM7** with your GIGA's port. The UART adapter will have a different port.
3. For a new development installation run `python scripts/build.py setup` once. It installs the pinned GIGA board support and Ethernet library. The project machine already has these dependencies.
4. Choose the output you will actually show. Start with Ethernet if the shield is identified and compatible, or USB if you are bringing up the FPGA first. The following builds **one board, one channel, 1 MHz**. The 100 µs response wait is a provisional bench setting.

   ```powershell
   $profile = 'ethernet'    # use 'usb' for USB forwarding
   $boards = 1
   $channels = 1
   $gigaPort = 'COM7'       # replace with the actual GIGA port
   python scripts/build.py arduino --profile $profile --boards $boards --channels $channels --hz 1000000 --prepare-us 100
   ```

5. After a successful build, upload the application binary to the **identified GIGA**. This replaces its current application. Close the Arduino Serial Monitor and any receiver using the GIGA COM port. The normal application binary is `giga.ino.bin`.

   ```powershell
   $image = "build/arduino/$profile-$boards-$channels/giga.ino.bin"
   Get-Item $image
   & $cli upload --fqbn $fqbn --port $gigaPort --input-file $image build/sketches/giga
   ```

6. Wait for the upload to finish successfully. The GIGA may reappear on a different COM port after reset. Check `& $cli board list` again. Unplug power before attaching the shield or jumpers. For USB forwarding the GIGA port carries binary frames; leave Serial Monitor closed.

## 4. Wire board 1 with all equipment unpowered

Disconnect USB cables and external supplies from the GIGA, Arty and UART adapter. Place them on a nonconductive surface. Label the first Arty **board 1 / address 0**.

### GIGA ↔ Arty collection link

Find the **JD** connector on the Arty. Match the pin-1 marking and both rows against the schematic for the board revision in your hands. **JD7 means physical contact 7**, directly across the two-row header from contact 1. JD7 through JD10 are four consecutive signal contacts in that row. Connector orientation appears mirrored when viewed from the other side. Use the markings and schematic to decide where to plug a wire. E2, D2, H2 and G2 below are FPGA package references for checking the report. [Digilent Arty schematic](https://digilent.com/reference/_media/programmable-logic/arty-a7/arty-a7-e2-sch.pdf) · [GIGA pinout](https://docs.arduino.cc/resources/pinouts/ABX00063-full-pinout.pdf)

| Wire | From | To | Job |
|---|---|---|---|
| 1 | GIGA **GND** | Arty **GND** | Common voltage reference. |
| 2 | GIGA **D11** | Arty **JD7** (E2, MOSI_4) | Commands and dummy bytes from the GIGA. |
| 3 | Arty **JD8** (D2, MISO_4) | GIGA **D12** | Reply and payload from the selected Arty. |
| 4 | GIGA **D13** | Arty **JD9** (H2, SCK_4) | SPI clock. |
| 5 | GIGA **D22** | Arty **JD10** (G2, spisel_4) | Chip select for board 1. Low selects this board. |

These assignments come from the **placed pin report** for the tracked Arty image. An older constraints file uses different names. If the actual image's pin report differs, use the reviewed mapping for that image and record the revision. [Placed I/O report](SLAVE/project_1.runs/impl_1/slave_wrapper_io_placed.rpt) · [Pin cross-reference](docs/PIN_MAPPING.md)

### UART adapter → Arty input channel 0

1. Connect adapter **GND** to an Arty **GND** pin.
2. Connect adapter **TXD** (transmit) to Arty **chipKIT IO4**, the baseline `UART_0_rxd` input on FPGA pin R12. This is a different connector from JD. The similarly numbered GIGA D4 serves a different purpose.
3. Leave the adapter's **RXD**, **5V**, **VCC** and **3V3** supply pins disconnected. The input-only trial needs TX and GND. Each board uses its own supported power input. Use 3.3 V logic throughout. Keep the generator idle until the receiver is ready.
4. With power still disconnected, check each jumper end to end with the meter's continuity setting. Check the two grounds and inspect for shifted connectors or accidental connections to power pins. Label the two USB cables **GIGA** and **source adapter**.

### PC output and analyzer

- **Ethernet:** Check the shield's schematic. The supported arrangement uses the six-pin SPI header for shield data, D10 for Ethernet chip select, and D4 for the unused SD card. Seat the shield squarely, including the six-pin connector. The GIGA uses its separate `SPI1` pins D11–D13 for the Arty. If the shield also drives those pins, use USB until its routing is resolved. Plug an Ethernet cable from the shield's RJ45 jack to a dedicated PC Ethernet interface or an isolated switch connecting the two. [Arduino Ethernet Shield Rev2](https://docs.arduino.cc/hardware/ethernet-shield-rev2/)
- **USB:** Leave the shield off. The GIGA USB-C data cable connects to the receiver PC. The UART adapter remains a separate device and cable.
- **Analyzer:** Connect analyzer ground to common GND. Attach four **input** probes to D22 (CS), D13 (SCK), D11 (MOSI) and D12 (MISO), preferably near the Arty end. In the analyzer select SPI, CS active low, Mode 0, MSB first, 8 bits, and trigger on falling CS. For a 1 MHz clock use a sample rate of at least 10 MS/s if available. Leave all analyzer power/output pins disconnected.

### If the available OBC test source uses SPI

Use this option in place of the UART adapter wiring. The collector wires on JD stay as listed above. With all devices off, connect the **separate source controller's** GND to Arty GND, its MOSI/COPI to Arty **chipKIT IO0** (V15), its SCK to **IO2** (P14) and its CS to **IO3** (T11). The source sketch ignores return data, so the source's MISO input may be left open. The Arty's corresponding MISO output is **IO1** (U16). Confirm this mapping and the channel-0 **SPI** switch position against the image.

If the source is a **second GIGA**, its generator sketch uses the default SPI header (COPI D90 and SCK D91) and D10 for CS. Run `python scripts/build.py emulator`. Identify the second GIGA's own programming port and load `build/arduino/emulator/spi_source.ino.bin` using the same CLI upload syntax with `build/sketches/spi_source` as the sketch. Keep the generator held in reset during system startup. For this option set the receiver's expected count to **4096** and release the generator reset after the receiver is running. Its default program sends 4096 indexed bytes from source 0/0 automatically. Skip the UART source command in section 7. [Generator defaults](emulator/spi_source/spi_source.ino)

## 5. Configure the PC and start the boards

1. **Ethernet only:** On Windows press **Win+R**, enter `ncpa.cpl`, and press Enter. Open **Properties** for the dedicated wired adapter, then **Internet Protocol Version 4 (TCP/IPv4) → Properties**. Record the old settings. Set IP address **192.168.50.1** and mask **255.255.255.0**. Leave gateway and DNS empty for this isolated link. Apply the change. Run `ipconfig` and confirm that address appears under the correct Ethernet adapter. The master uses **192.168.50.2** and connects to the PC on **TCP port 9000**. Allow that inbound connection on the bench interface if Windows Firewall prompts.
2. For the UART trial set the Arty's channel-0 input switch to Vishal's confirmed **UART** position. Power the equipment using its intended USB/power connections with common ground already connected. Keep the collector held in reset while the FPGA is being configured. Confirm the Arty's CS idles high even while the GIGA pins are in reset, using the slave's verified select bias. Keep the source idle and avoid driving an unpowered board.
3. If the Arty requires programming, connect its programming USB. In **Vivado Hardware Manager → Open Target → Auto Connect**, identify the Arty A7-100T, choose **Program Device**, select the approved `.bit`, and program it. When the application is separate, open the matching Vitis workspace and its hardware launch configuration, select the same JTAG target and **MicroBlaze** processor, load the matching `.elf`, then **Run/Resume**. If the approved bitstream already contains the application, follow its startup procedure. Confirm the agreed application-ready indication and zero the channel counters. Power cycling a volatile image requires loading it again. [AMD programming instructions](https://docs.amd.com/r/2025.1-English/ug1400-vitis-embedded/Program-Device) · [AMD launch configurations](https://docs.amd.com/r/2025.1-English/ug1400-vitis-embedded/Launch-Configurations)
4. Connect the UART adapter to the PC and identify its COM port in **Device Manager → Ports (COM & LPT)**, comparing with the adapter unplugged if necessary while it is isolated. The examples use **COM6 for the source** and **COM7 for the GIGA**. Substitute the actual values. Keep both serial terminals closed.
5. For Ethernet, start the receiver below, then release the GIGA reset. For USB, release the GIGA reset, wait for its COM port to appear, then start the USB receiver. In both cases leave the source idle until the receiver is running.

   **Ethernet receiver, terminal A**

   ```powershell
   python -m host.receiver --bind 192.168.50.1 --port 9000 --verify-pattern sequence --expect-bytes 528 --stop-at-count
   ```

   **USB receiver alternative, terminal A**

   ```powershell
   python -m host.receiver --serial COM7 --baud 115200 --verify-pattern sequence --expect-bytes 528
   ```

   The Ethernet receiver prints `Listening on 192.168.50.1:9000`. This confirms the PC opened its listener. The later payload check proves the connection carried data. On USB, 115200 is the serial-port setting for the GIGA's USB link. The Arty's input UART speed is separately configured.

## 6. Check that the GIGA can see the empty Arty

1. Arm the analyzer with the source idle. Look for repeated active-low pulses on D22 and bursts of clock on D13. The firmware starts another polling cycle as soon as the previous one finishes.
2. Zoom in on one CS-low pulse. For board 0, channel 0, MOSI first sends **`00`** (STATUS). The clock pauses while CS stays low. The GIGA then sends three zero bytes to clock out the response.
3. An empty, responding Arty using P1 returns **`01 00 00`** on MISO during those last three bytes. The first byte acknowledges STATUS. The next two give the count. Ignore MISO while the request itself is being sent. CS goes high at the end.
4. If you see only `FF FF FF` or `00 00 00`, diagnose the return path or rejection before treating the board as working. A power LED, clocks, or a listening PC alone cannot establish a successful STATUS reply.

## 7. Send the first 528 bytes and show the result

1. With terminal A running and all counters starting at zero, send a finite, repeatable pattern in **terminal B**. The command uses a deliberately slow rate suited to the baseline 9600-baud input. Replace COM6 if necessary.

   ```powershell
   python -m emulator.source --uart COM6 --baud 9600 --slave 0 --channel 0 --pattern sequence --count 528 --burst 128 --rates 400
   ```

2. Terminal B should finish with `generated` equal to **528**. Terminal A should finish with `received` equal to **528**, `integrity_errors` equal to **0**, and source `0/0` reporting **528 received**, **0 sequence errors** and **0 pattern errors**. In terminal A, run `$LASTEXITCODE`; expect **0**. Unknown physical source counters can appear as `null`. Use the generator's independent count and the Arty's own counters for those measurements.
3. Explain what the audience saw: the PC generated indexed bytes, the Arty received and buffered them, the GIGA read the buffered bytes, and the PC verified their contents and order. A slow UART can give **several smaller SPI reads** during this trial. The source's burst size controls the generator; the bytes present at each GIGA poll determine each READ size.
4. Save the generator and receiver output, analyzer capture, actual pin map, board addresses and firmware revisions. A finite matching count verifies this run. A claim about the maximum ring occupancy also needs the FPGA's own high-water measurement because polling can miss peaks between samples.

### Show exactly one 528-byte SPI read

Repeat as a **fresh acquisition**. Stop the receiver, keep the GIGA held in reset, restart the verified Arty application with an empty ring, and start the UART source command above from byte zero. On the Arty confirm that **528 bytes are queued** and that the ring can hold them. Keep the source stopped. Re-arm the analyzer and start the Ethernet receiver before releasing the GIGA. For USB, open the receiver as soon as its COM port enumerates; the GIGA has bounded buffering for this single read.

| Analyzer event | Expected bytes for Arty 1 / channel 0 |
|---|---|
| CS goes low for STATUS | GIGA sends `00`. After the preparation pause the Arty returns `01 10 02`. |
| Why this means 528 | The two length bytes are low byte first. Hexadecimal `0210` equals 528. |
| CS goes high, then low for READ | GIGA sends `40 10 02`. After the pause the Arty replies `41 10 02`. |
| Payload and finish | With the same CS still low, the GIGA clocks **528 payload bytes**, oldest first. READ occupies **534 byte-times**: 3 request, 3 response header, 528 payload. CS then goes high. |
| Independent check | Host shows **one data frame**, 528 received bytes and zero integrity errors. The next successful STATUS reports zero if the source stayed idle. |

For a second teaching example, repeat the fresh-acquisition procedure with **127** everywhere a byte count of 528 appears in the source/receiver commands. Preload the ring **before** releasing the master. Expect four equal STATUS observations of 127. After three unchanged comparisons the GIGA reads the complete residual. Preloading **128** instead makes it eligible on the first polling cycle. Reset the generator position, master offsets, Arty ring and PC receiver between these independent trials.

## 8. Add physical boards 2, 3 and 4, one at a time

**Before connecting two MISO outputs together:** The tracked Arty design exports MISO as an output and leaves its output-enable signal unconnected. Multiple boards could drive the shared wire simultaneously. Obtain an image with verified deselection behaviour first. With each candidate board isolated, have the FPGA developer test MISO with CS high and a weak external pull-up and then a weak pull-down to 3.3 V logic levels (for example, 10 kΩ to 3.3 V, then 10 kΩ to ground). An input probe should follow each bias when the board is deselected and see a valid driven reply when selected. Check deselection and reset/startup behaviour. A constant high reading alone cannot prove release. Correct the FPGA design before paralleling outputs if the test fails.

### Wiring and profile for each stage

Leave each board's external channel input independent. Connect the GIGA clock and outgoing data to all boards, and join qualified return outputs to D12. Every Arty needs common ground. Give **each board its own select wire**. Firmware P1 checks both the physical select and the encoded address.

| Physical board | Slave wire ID and default host ID | Its JD10 select connects to | Collection connections shared by every board |
|---|---:|---|---|
| 1 | 0 | GIGA D22 | JD7 → D11 wire, JD8 → D12 wire, JD9 → D13 wire, GND → GND |
| 2 | 1 | GIGA D23 | Same |
| 3 | 2 | GIGA D24 | Same |
| 4 | 3 | GIGA D25 | Same |

1. **Board 2.** Configure Vishal's slave application on board 2 for wire ID **1** using its documented setting. Keep board 1 at **0**. With power off add board 2's ground, three shared lines and separate D23 select. Build and upload the Ethernet collector with `$boards = 2`, `$channels = 1`. Use the compile and upload commands in section 3, recomputing `$image`. Follow the same power/program/start sequence as for board 1.
2. **Board 3.** Set its wire ID to **2** and add its select to **D24** with power off. The current build script accepts **1, 2 or 4** board slots. For a three-board bench, use the four-slot profile with the fourth slot **disabled**. In `firmware/giga/config.h`, under `#if OBC_BOARDS == 4`, leave the third entry enabled and change only the fourth entry's last value as shown below. Build with `$boards = 4`, `$channels = 1`, then upload. The scheduler skips the disabled slot. D25 stays reserved.

   ```cpp
   {2, 2, 24, OBC_CHANNELS, true}, {3, 3, 25, OBC_CHANNELS, false},
   ```

3. **Board 4.** Set its wire ID to **3**, power off and connect its select to **D25**. Restore the last `false` above to `true`, rebuild the four-slot profile, then upload again. The board-3 and board-4 builds use the same output directory, so record which build was actually loaded.
4. At every stage start with the **same qualified 1 MHz** timing and **one input channel per board**. On the analyzer confirm only one select is low at any instant. Channel-0 STATUS request bytes for boards 1–4 respectively are `00`, `10`, `20`, `30`; the corresponding acknowledged reply headers are `01`, `11`, `21`, `31`. Check on the individual board's CS trace. If an earlier board fails only after adding another, isolate the new board and recheck address, MISO release, grounds and wiring.

### Prove that the additional boards carry independent data

For one combined trial, connect a separate 3.3 V UART TX and common ground to **IO4 on each tested Arty**. One PC can drive several USB-to-UART adapters. Label their actual COM ports. If you have only one adapter, do one addressed-input trial at a time: stop the run, power off before moving its wire, and start a fresh acquisition expecting 528 bytes from just that board. This tests the shared master bus with one active source. Simultaneous ingress needs independent sources.

1. Start each combined trial with clean rings, source counters and master offsets. Use the same Ethernet receiver command as section 5, changing `--expect-bytes` to **1056** for two boards, **1584** for three, or **2112** for four.
2. Run one source command per attached adapter. Here are four example ports. Execute just the lines for the boards present. Use separate terminals to overlap their traffic if desired.

   ```powershell
   python -m emulator.source --uart COM6  --baud 9600 --slave 0 --channel 0 --count 528 --rates 400
   python -m emulator.source --uart COM8  --baud 9600 --slave 1 --channel 0 --count 528 --rates 400
   python -m emulator.source --uart COM9  --baud 9600 --slave 2 --channel 0 --count 528 --rates 400
   python -m emulator.source --uart COM10 --baud 9600 --slave 3 --channel 0 --count 528 --rates 400
   ```

3. Confirm **528 received for each enabled source** (`0/0`, `1/0`, `2/0`, `3/0` as applicable), correct aggregate, zero integrity errors and receiver exit code 0. The source ID is embedded in the pattern, so swapped source wires can be detected even when the grand total matches. Save the evidence before adding the next board.
4. After the board count works, increase `$channels` to **4** and rebuild/reload. Obtain the actual pin map and input settings for channels 1–3 on **that specific image**, wire their sources and set each emulator's `--channel` accordingly. Four boards × four channels gives sixteen distinct streams. Qualifying a higher SPI clock is a separate trial with measured FIFO refill, signal quality and occupancy under load.

## 9. If a checkpoint fails

| What you see | First thing to check |
|---|---|
| GIGA does not appear or upload fails | Use a data-capable USB cable and identify the COM port again. Close the receiver/Serial Monitor and confirm the selected target is the GIGA M7. |
| FPGA programming completes but every STATUS fails | Check that the matching MicroBlaze application is running, its address is correct, and it is ready to answer the P1 request. |
| Clock and commands present, MISO always high or low | Check JD7/JD8 orientation, JD10 select, common ground and return-wire continuity with power off. Inspect the slave reply on the Arty side and the preparation pause. |
| Empty STATUS works; occupancy never increases | Check adapter **TX → Arty IO4**, switch position, actual baud and Arty receive counter. Verify the source adapter COM port and voltage. |
| Receiver says it cannot bind, or stays at “Listening” | Confirm 192.168.50.1 belongs to the wired PC adapter, port 9000 is free, Ethernet link lights are on, firewall permits the connection and the GIGA has the Ethernet profile. |
| Good totals but pattern/offset errors | Check source ID, channel and zero starting offsets. Inspect a known SPI payload. The host CRC begins after collection, so known-pattern verification is needed to expose earlier corruption. |
| Small reads work; a preloaded 528-byte read fails | Capture the length bytes, CS boundary and payload around byte 256. Check the slave's 256-byte FIFO refill and read-pointer commit with Vishal. |
| One board works alone but fails on the shared bus | Disconnect power. Isolate the last board, check its independent CS and address, and repeat the deselected-MISO test before reconnecting it. |

**Shutdown:** Stop the sources first, let the receiver finish, save the results, then remove power before moving jumpers or the shield. Restore the PC adapter's previous IP settings when the isolated bench test is finished.
