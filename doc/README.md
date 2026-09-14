# PaperFlux — Documentation

Reference material for the PaperFlux hardware.

---

## Contents

| Path | Contents |
|---|---|
| [bom.xlsx](bom.xlsx) / [bom.numbers](bom.numbers) | Bill of materials: references, values, footprints, quantities |
| [ibom/ibom.html](ibom/ibom.html) | Interactive BOM. The up-to-date copy is [../ecad/ibom/ibom.html](../ecad/ibom/ibom.html) |
| [datasheets/](datasheets/) | Datasheets of the main components |
| [images/](images/) | Project photos |

The BOM and the iBOM are exported from the [KiCad project](../ecad/). When they
disagree with the schematic, the schematic is right.

---

## Datasheets

| File | Component | On the current board |
|---|---|---|
| [AP33772S.pdf](datasheets/AP33772S.pdf) | USB-C PD 3.1 sink controller | U2 |
| [AP33772S-user-guide.pdf](datasheets/AP33772S-user-guide.pdf) | AP33772S register map and I²C protocol | U2 |
| [AP33772.pdf](datasheets/AP33772.pdf) | Previous-generation PD sink controller | — |
| [AP63203.pdf](datasheets/AP63203.pdf) | 2 A, 3.3 V buck converter | U3 |
| [DMN3009SFG.pdf](datasheets/DMN3009SFG.pdf) | 30 V N-channel MOSFET, output switch | Q1, Q2 |
| [WE-MAPI3015.pdf](datasheets/WE-MAPI3015.pdf) | Würth power inductor | L1 |
| [PCA9306.pdf](datasheets/PCA9306.pdf) | I²C voltage level translator | U4 |
| [ESP32-C3-MINI-1.pdf](datasheets/ESP32-C3-MINI-1.pdf) | ESP32-C3 module | U6 |
| [ESP32C3-design-guide.pdf](datasheets/ESP32C3-design-guide.pdf) | Espressif hardware design guidelines | — |
| [ESP32-C3-WROOM-02.pdf](datasheets/ESP32-C3-WROOM-02.pdf) | Alternative ESP32-C3 module | — |
| [TPD4E05U06.pdf](datasheets/TPD4E05U06.pdf) | USB ESD protection | — (the board uses a TPD4E02B04) |
| [USB4110.pdf](datasheets/USB4110.pdf) | GCT USB-C receptacle | — (the board uses a JAE DX07S016) |
