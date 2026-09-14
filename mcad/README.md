# PaperFlux — Mechanics

FreeCAD model of the PaperFlux enclosure, designed around the thermal printer and
the [PaperFlux board](../ecad/).

---

## Files

| File | Contents | Edit or regenerate with |
|---|---|---|
| [enclosure.FCStd](enclosure.FCStd) | Source model | FreeCAD 1.1 |
| [enclosure.3mf](enclosure.3mf) | Printable mesh of the case, 82 × 58 × 62 mm | Exported from FreeCAD |
| [ecad.step](ecad.step) | 3D model of the assembled board | Exported from KiCad |

---

## Model structure

`enclosure.FCStd` contains three parts:

| Object | What it is |
|---|---|
| `thermal-printer` | Simplified printer body, used as a reference volume |
| `case` | The enclosure: a padded sketch 62 mm tall, filleted, with 6 mm chamfers, shelled to 2.3 mm walls |
| Imported board | `ecad.step`, placed to check fit and connector access |

---

## Workflow

1. **After changing the PCB**, re-export the board from `ecad/`:

   ```bash
   kicad-cli pcb export step --force --output ../mcad/ecad.step ecad.kicad_pcb
   ```

   Then, in FreeCAD, replace the imported board with the new STEP file.

2. **After changing the case**, select the `case` body and use
   *File → Export → 3D Manufacturing Format (\*.3mf)*. Overwrite
   `enclosure.3mf`, then slice that file.

Commit `enclosure.3mf` along with `enclosure.FCStd`, so the printable file always
matches the model.

FreeCAD backups (`*.FCBak`, `*.FCStd1`…) are gitignored.
