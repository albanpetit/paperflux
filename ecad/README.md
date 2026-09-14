# PaperFlux — Electronics

KiCad project for the PaperFlux board. It takes power from a USB-C PD charger,
passes the negotiated voltage on to a thermal printer, and runs the
[firmware](../fw/) on an ESP32-C3.

| | |
|---|---|
| Size | 33.55 × 50.05 mm, 4 M2 mounting holes |
| Stackup | 4 layers, 1.58 mm, ENIG finish |
| Fabrication | AISLER. The project ID is in the PCB title block |
| KiCad | Project saved with KiCad 10 |

---

## Opening the project

The Espressif symbols and footprints come from a git submodule. Fetch it first,
or the ESP32-C3 module will show as missing:

```bash
git submodule update --init
```

Then open [ecad.kicad_pro](ecad.kicad_pro).

---

## Circuit

### Power path

```text
USB-C VBUS ─ R6 (5 mΩ) ─ Q2 ─ Q1 ─┬─ VCC ─ J3 (printer power)
               │           │       │
           AP33772S ── PWR_EN      └─ AP63203 buck ─ +3V3 ─ ESP32-C3
```

- **AP33772S (U2)** negotiates the PD contract over CC1/CC2, measures current
  through R6 and temperature through NTC1. It switches the output through the
  back-to-back MOSFETs Q1/Q2 (DMN3009SFG).
- **VCC**, the switched output, feeds the printer terminal J3 and the
  **AP63203 (U3)** 3.3 V buck. The ESP32-C3 is therefore powered through the
  PD switch.
- **R4/R5 (5.1 kΩ)** are the CC pull-downs that identify the board as a sink.

### Logic

- **ESP32-C3-MINI-1 (U6).** Its native USB is wired straight to the USB-C
  data lines, which carry flashing and the serial console. The same connector
  carries the PD contract.
- **I²C.** The ESP32-C3 talks to the AP33772S (address `0x52`) through a
  **PCA9306 (U4)** level shifter: 3.3 V on the MCU side (GPIO5 = SDA, GPIO6 =
  SCL), 5 V on the controller side, from the AP33772S internal regulator.
- **ESD protection.** A **TPD4E02B04 (U1)** protects D+, D−, CC1 and CC2.
- **Buttons.** SW1 (RESET) pulls `EN` low, SW2 (BOOT) pulls GPIO9 low.
  GPIO2 and GPIO8 are pulled up for a normal boot.

### Connectors

| Ref | Part | Pinout |
|---|---|---|
| J1 | USB-C receptacle, USB 2.0 (JAE DX07S016JA1R1500) | VBUS, CC1/CC2, D+/D− |
| J2 | JST PH 5-pin, vertical, labelled *Printer* | 1 GND · 2 NC · 3 TX (GPIO4) · 4 RX (GPIO10) · 5 NC |
| J3 | 5.08 mm terminal block, labelled *POWER* | 1 VCC (negotiated PD voltage) · 2 GND |

### LEDs

| Ref | Lit when |
|---|---|
| D1 | VBUS is present on the USB-C connector |
| D2 | Driven by the AP33772S `LED` pin: PD status |
| D3 | The 3.3 V rail is up |

---

## Files

| Path | Contents |
|---|---|
| [ecad.kicad_sch](ecad.kicad_sch) | Schematic, single sheet |
| [ecad.kicad_pcb](ecad.kicad_pcb) | 4-layer layout |
| [lib/AP33772S.kicad_sym](lib/AP33772S.kicad_sym) | AP33772S symbol, not in the KiCad library |
| [lib/SRP4020TA.pretty/](lib/SRP4020TA.pretty/) | Bourns SRP4020TA inductor footprint, not used by the current layout |
| `lib/espressif/` | [espressif/kicad-libraries](https://github.com/espressif/kicad-libraries) submodule |
| [gerber/](gerber/) | Gerbers, drill files and Gerber job file |
| [ibom/ibom.html](ibom/ibom.html) | Interactive BOM, for hand assembly |

The exported 3D model of the assembled board lives in [../mcad/ecad.step](../mcad/).
The bill of materials and datasheets are in [../doc/](../doc/).

---

## Manufacturing outputs

> [!WARNING]
> The files in `gerber/` were exported on 24 November 2024 with KiCad 8. The
> schematic and layout have changed since. **Regenerate them before ordering
> boards.**

To regenerate, from `ecad/`:

```bash
kicad-cli pcb export gerbers --output gerber/ ecad.kicad_pcb
kicad-cli pcb export drill   --output gerber/ ecad.kicad_pcb
```

The interactive BOM is generated with the
[InteractiveHtmlBom](https://github.com/openscopeproject/InteractiveHtmlBom)
plugin, into `ibom/`.

To update the enclosure after a layout change, export the board as STEP to
`../mcad/ecad.step`:

```bash
kicad-cli pcb export step --force --output ../mcad/ecad.step ecad.kicad_pcb
```

KiCad's local files (`*.kicad_prl`, `fp-info-cache`, `*-backups/`,
`_autosave-*`) are gitignored.
