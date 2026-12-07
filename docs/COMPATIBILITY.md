# FPGA handoff assessment

Evidence baseline: `f374ee82f3fbec3b72ce0b405e3f655b7f145924`. The tracked export describes a MicroBlaze hardware platform. Physical integration still needs the matching application, a corrected or reconciled constraint set, and agreement on the compact protocol.

## Evidence index

Line numbers below refer to these repository files at the baseline.

| Key | Path |
| --- | --- |
| BD | [SLAVE/project_1.srcs/sources_1/bd/slave/slave.bd](../SLAVE/project_1.srcs/sources_1/bd/slave/slave.bd) |
| HWH | [SLAVE/project_1.gen/sources_1/bd/slave/hw_handoff/slave.hwh](../SLAVE/project_1.gen/sources_1/bd/slave/hw_handoff/slave.hwh) |
| Top | [SLAVE/project_1.gen/sources_1/bd/slave/hdl/slave_wrapper.v](../SLAVE/project_1.gen/sources_1/bd/slave/hdl/slave_wrapper.v) |
| Project | [SLAVE/project_1.xpr](../SLAVE/project_1.xpr) |
| XDC | [SLAVE/constraints_slave_updated.xdc](../SLAVE/constraints_slave_updated.xdc) |
| I/O | [SLAVE/project_1.runs/impl_1/slave_wrapper_io_placed.rpt](../SLAVE/project_1.runs/impl_1/slave_wrapper_io_placed.rpt) |
| Utilization | [SLAVE/project_1.runs/impl_1/slave_wrapper_utilization_placed.rpt](../SLAVE/project_1.runs/impl_1/slave_wrapper_utilization_placed.rpt) |
| Timing | [SLAVE/project_1.runs/impl_1/slave_wrapper_timing_summary_routed.rpt](../SLAVE/project_1.runs/impl_1/slave_wrapper_timing_summary_routed.rpt) |

The `slave.hwh` member in [SLAVE/slave_wrapper.xsa](../SLAVE/slave_wrapper.xsa) matches the standalone HWH line for line after newline normalization. The embedded `slave_wrapper.bit` and the tracked implementation bitstream have identical SHA-256 digest `1c372ddb9f733e70e399d7213a3c8903994b6c78a74a6026c49b18225be617b3`. The export also contains BDA, MMI, NTS and platform metadata. This comparison identifies files on disk. The image and application running on the available board require independent identification.

## Implementation and gaps

| Subject | What the baseline establishes | Integration consequence |
| --- | --- | --- |
| Target and tooling | Project lines 11 and 46 select xc7a100tcsg324-1 and the Arty A7-100. Utilization line 3 records Vivado 2025.1. BD lines 33–57 list MicroBlaze, local memory, peripherals and timer. | Obtain the Vitis 2025.1.1 application and BSP used for the physical firmware. Tool version and application behaviour remain unverified. |
| SPI instances | BD lines 3055–3083 map logical instances 0–4 at 0x44A00000 through 0x44A40000 in 64 KiB steps. BD lines 2465–2470 and 2493–2498 distinguish logical IDs from generated XCI names. Lines 2763–2819, 2865–2893 and 2963–3021 connect MOSI, MISO, SCK and select. | The topology supports the planned roles 0–3 for OBC reception and 4 for the master. Firmware role assignment and operation need inspection. The 64 KiB peripheral address windows contain registers. |
| SPI FIFO, width, operation | HWH lines 6319–6330, 7339–7350, 8359–8370, 9379–9390 and 10399–10410 configure 256 entries, 8-bit words, standard SPI. | Runtime SPICR controls slave operation, bit order, CPOL and CPHA. Read the initialized registers and capture a known transaction to verify Mode 0/MSB first. |
| Clocks | HWH line 13263 requests 100 MHz. BD lines 2903–2939 distribute the same clock to AXI and each external SPI reference input. Timing line 161 gives 100 MHz for clk_out1. SPI4 has frequency ratio 4 (HWH line 10405). | The GIGA supplies a separate wire SCK. AMD requires external clock synchronization to AXI in slave mode at ratio 4. Have the FPGA owner review the CDC, regenerate the design for independently clocked input as necessary, constrain it and qualify the selected rate. Running the GIGA at 1 MHz alone does not establish synchronization. |
| Timing quality | Timing lines 145–150 report closure against the supplied constraints. Lines 61–63 report 32 ports missing input delays and 13 missing output delays. | External SCK/data phase margins and 20 MHz remain bench and timing-constraint review items. |
| UART | BD lines 2672–2694 and 3090–3108 show four instances at 0x40600000 through 0x40630000. HWH lines 11350–11357, 11721–11728, 12092–12099 and 12463–12470 configure each for 9600 baud, 8 bits and no parity. | Use 9600 for initial UART input with this image and a matching app. A fifth 115200-baud debug port and four 1 Mbps inputs require a revised design, baud/error analysis and measurement. |
| Memory | HWH lines 12797–12798 configure 2048 words of 32 bits in data BRAM. BD lines 3035–3038 expose 8 KiB at 0xC0000000. Separate instruction/data-local segments map at zero (BD lines 3110–3124). Utilization lines 107–111 report 15 of 135 block RAM tiles used. | Four 64 KiB rings need 262144 data bytes, 32 times the current 8192-byte data region. Raw tile headroom is encouraging but physical aspect ratios, parity, software and routing matter. Request a resized design, link map and placed report. Restrict initial physical workloads to the verified per-channel capacity. |
| GPIO and interruptions | Top lines 47–79 and I/O lines 45, 47, 83–84, 168, 186, 316–317 expose switch and LED signals. BD lines 2769–2851 route SPI, UART and timer interrupts. BD lines 2034–2039 and 3085–3089 instantiate/address the timer. | Protocol selection, activity indications, uninterrupted ingest, scheduling ownership and timer removal need the application or a revised handoff. An instantiated interrupt does not establish an ISR latency bound. |
| Chip select and MISO | BD lines 3017–3020 connect the external select directly to SPI4 `spisel`. Top lines 49–53 and HWH lines 10450–10455 expose `io1_o` as an output with `io1_t` unconnected. I/O line 93 reports an output pin. | Select is active low per the IP contract. A shared MISO needs physical output enable qualified by selection, e.g. a reviewed OBUFT implementation. Qualify high impedance during deselection and reset before joining slave output wires. |
| Constraints | Project lines 154–161 reference a machine-specific XDC location. Tracked XDC lines 119–124 constrain obsolete SPI4 net names. Top lines 49–79 and I/O lines 93, 111, 147 and 165 describe different nets and balls. | Have the FPGA owner reconcile the active XDC with the programmed bitstream and confirm the board revision. See the [pin mapping](PIN_MAPPING.md). |

AMD documents both the ratio-4 synchronization dependency and the requirement to preload transmit data in slave mode. Runtime clock and mode fields are defined in SPICR. [Slave mode](https://docs.amd.com/r/en-US/axi_quad_spi/AXI4-Lite-Interface-SPI-Slave-Mode-Standard-SPI-Configuration-in-Legacy-Mode-Only) · [SPI control register](https://docs.amd.com/r/en-US/pg153-axi-quad-spi/SPI-Control-Register) · [Select and data pin definitions](https://docs.amd.com/r/en-US/pg153-axi-quad-spi/Port-Descriptions)

## Application and protocol evidence

An inventory of tracked source files under `SLAVE/` found generated IP simulation models and two copies of the MicroBlaze boot-loop ELF. The generated MicroBlaze IP manifest lists the boot-loop asset at `SLAVE/project_1.gen/sources_1/bd/slave/ip/slave_microblaze_0_0/slave_microblaze_0_0.xml:26422`. The inventory yielded no Vitis application source, linker map, BSP `xparameters.h`, standalone protocol specification or application ELF. The simulation directory describes its generated contents in `SLAVE/project_1.ip_user_files/README.txt:1`.

The repository consequently provides no implementation evidence for command bit positions, wire address mapping, ACK/error flags, status contents, full-ring sentinel, length byte order, dummy values, CS phase boundaries, response turnaround, maximum inter-byte gap, retry safety or read-pointer commit. The CPU's little-endian boot image does not determine serial field order. The compact STATUS/READ envelopes come from the project requirements. Treat the definitions in the [proposed ICD](ICD.md) as candidates for joint review.

The pre-existing `MASTER/` tree describes an FPGA-based MicroBlaze master with Ethernet Lite and four FIFO instances. See `MASTER/master.srcs/sources_1/bd/design_1/design_1.bd:16` and lines 102–108. It supplies neither a GIGA board support package nor evidence that a slave implements the proposed protocol.

## Handoff for the first transfer

1. Associate a slave application revision, bitstream digest, XSA, linker map and active XDC with the board. Confirm the hardware and software ring capacities and overflow policy for every configured channel.
2. Compare both implementations against the same ICD revision and golden packets. Use a non-palindromic length such as 528 (0x0210), empty and full status, wrong addresses, rejected reads and aborted reads at header, payload and final byte. Observe the ring tail before and after each transaction.
3. Measure the delay between the last command bit and the first valid response bit, RX servicing during TX, and underflow under concurrent input. At 20 MHz a 256-byte FIFO drains in 102.4 microseconds. At 1 MHz it drains in 2.048 milliseconds. At half empty the remaining service window halves. These are ideal clocking bounds. Include interrupt latency, data preparation and CPU contention in measured budgets.
4. Compare external-generator counts and content with host output with reception continuing. Capture a maximum-size logical read spanning multiple FIFO refills. Record clock, waveform, counters, input pattern and occupancy at each endpoint. A synthetic internal FPGA source can exercise buffering and readout independently of external input pins.
