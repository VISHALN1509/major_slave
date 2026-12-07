# Engineering decisions

| Decision | Rationale and review trigger |
|---|---|
| Use firmware/ alongside original uppercase Vivado directories | Windows treats MASTER and master as the same path. The new tree keeps MCU changes independent of both FPGA projects |
| Treat P1 as an integration proposal | A matching Vitis application and mutually approved codec were absent from the baseline. Both developers must endorse full-buffer encoding, byte order, commit semantics and CS timing |
| Use one read slot and one serialized output slot | Reserves the maximum snapshot before destructive service and bounds RAM independently of channel count. A stalled output preserves the current selected set |
| Keep sequential order replaceable | A validated slot permutation allows experiments while the guide's eligibility rules remain fixed |
| Use separate SPI controllers | The pinned GIGA core exposes SPI1 on D11–D13 and SPI on the separate shield header. Confirm the actual shield routing |
| Use static IPv4 and a WIZnet client for the bench | A dedicated PC address removes DHCP timing from initial integration. Select the adapter again after the shield model is known |
| CRC at the host framing boundary | Detect framing/payload damage after collection while preserving the compact SPI handshake. Deterministic source records test the whole chain |
| Start at 1 MHz and sweep only with traces | The 100 MHz FPGA reference and analytical 2.25 MB/s represent different clocks and assumptions. Source-level review alone cannot establish timing margin |
