# Single-slave bench connections

This worksheet pairs the GIGA R1 WiFi M7 profile with the **placed I/O of the baseline Arty image**. Physical wiring is pending. Match the programmed image, Arty revision and actual shield to this worksheet first. The tracked constraint file alone gives different SPI4 pins.

## FPGA collection bus

| Signal | GIGA pin | Direction | Baseline Arty A7-100T connection | Placed report line |
| --- | --- | --- | --- | --- |
| MOSI / COPI | D11, PJ10 | GIGA to FPGA | JD pin 7, E2, MOSI_4 | 111 |
| MISO / CIPO | D12, PJ11 | FPGA to GIGA | JD pin 8, D2, MISO_4 | 93 |
| SCK | D13, PH6 | GIGA to FPGA | JD pin 9, H2, SCK_4 | 165 |
| Slave 1 select | D22, PJ12 | GIGA to FPGA | JD pin 10, G2, spisel_4 | 147 |
| Ground | GND | Common reference | Arty GND | board markings |

The Arduino core calls this bus `SPI1`. Header numbering above uses the **physical Pmod contact numbers** printed on the schematic. The report gives LVCMOS33 on all four FPGA signals. Use common ground and 3.3 V logic between separately powered boards. For this connection leave the Pmod power contacts unused. [Vivado placed I/O report](../SLAVE/project_1.runs/impl_1/slave_wrapper_io_placed.rpt) · [Digilent master constraints for Arty A7-100 Rev D/E](https://github.com/Digilent/digilent-xdc/blob/master/Arty-A7-100-Master.xdc) · [Arduino GIGA pinout](https://docs.arduino.cc/resources/pinouts/ABX00063-full-pinout.pdf)

Reserve D23 (PG13), D24 (PG12) and D25 (PJ0) for the corresponding select input on physical boards 2, 3 and 4. All chip selects idle high. During reset verify external select bias and confirm each deselected FPGA releases MISO before joining multiple outputs. The baseline FPGA exposes no connected MISO output enable. Also review its SPI clock-domain constraints before bench operation. [GIGA variant definitions](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/variants/GIGA/variant.cpp) · [Compatibility assessment](COMPATIBILITY.md)

## Ethernet and USB

For a shield with the Arduino Ethernet Shield Rev2 routing, reserve the six-pin ICSP SPI connector and use the core's default `SPI` object. The GIGA core assigns CIPO to D89 (PG9), COPI to D90 (PD7) and SCK to D91 (PB3). D10 selects the Ethernet controller and D4 selects the microSD slot. Keep unused SD deselected and identify the exact shield controller, logic levels and header paths upon receipt. The split between Ethernet and FPGA SPI is supported by the GIGA variant and is pending validation with the actual shield. The Plan B forwarding path uses the GIGA USB serial port. [GIGA user manual](https://docs.arduino.cc/tutorials/giga-r1-wifi/cheat-sheet/) · [Arduino core pin definitions](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/variants/GIGA/pins_arduino.h) · [Shield SPI and select pins](https://docs.arduino.cc/tutorials/ethernet-shield-rev2/web-server)

## OBC emulator to channel 0

The baseline I/O report maps MOSI_0, MISO_0, SCK_0 and spisel_0 to V15, U16, P14 and T11 respectively (lines 358, 341, 285 and 318). These correspond to Arty chipKIT IO0, IO1, IO2 and IO3. Connect the external 3.3 V SPI generator as controller, sharing ground. In an input-only test leave the generator's CIPO disconnected if unused. For UART input, connect the generator TX to UART_0_rxd at R12 (chipKIT IO4, line 301). The matching UART TX output is T14 (IO5, line 321). The checked-in UART0 handoff specifies 9600 baud, eight data bits and no parity. The slave owner must identify the active application and switch selection for the chosen input. [Placed I/O](../SLAVE/project_1.runs/impl_1/slave_wrapper_io_placed.rpt) · [Digilent connector mapping](https://github.com/Digilent/digilent-xdc/blob/master/Arty-A7-100-Master.xdc)

## Bring-up record

Record board revisions, firmware revisions, XSA and bitstream hashes, connector orientation, powered-off continuity, and shield CS routing. With one board, capture CS, SCK, COPI and CIPO together. Check idle and selected levels, measured clock, edge alignment, turn-around and ring pointer behaviour. Check deselected high impedance under external weak bias on an isolated output. Inspect SCK edges at the receiving pin at each speed and after adding each board. The 1 MHz start and 20 MHz target are requested settings.
