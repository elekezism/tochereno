# "My Oasis" plant stake – laser files

| File | Use |
|---|---|
| `my-oasis-stake.svg` | Main file (LightBurn, xTool Creative Space, Glowforge, Inkscape). Units mm, 1:1. |
| `my-oasis-stake.dxf` | Same design for RDWorks / LaserCAD / CAD tools (units mm). |
| `preview.png` | How the finished stake looks. |
| `generate.py` | Script that builds the files (edit sizes/text here and re-run). |

**Size:** head 50.8 × 25.4 mm (2 × 1 in), stem 5 mm wide × 50.8 mm long, total 76.2 mm (3 in).
Material 2 mm plywood / basswood. Fits pots 2–3 in (5–7.5 cm).

## Layers
- **ENGRAVE** – black fill: title, hearts, cactus, succulent, agave, ruler. All shapes are merged, so Fill mode leaves no holes.
- **CUT** – red 0.1 mm hairline: outer outline + 1.5 mm hole. Run **after** the engraving.

Text is already converted to paths – no fonts needed to open the file.

## Starting settings (test on scrap first)
| Laser | Engrave (Fill) | Cut 2 mm ply |
|---|---|---|
| 10 W diode | 3000 mm/min, 60 %, 0.08 mm interval | 300 mm/min, 100 %, 2 passes |
| 40–60 W CO₂ | 300 mm/s, 18 %, 0.08 mm interval | 15 mm/s, 60 %, 1 pass |

Ruler ticks are 1/4 in apart (labelled 1 in, 1.5 in, 2 in).
To cut many at once, copy the design and leave ~2 mm between pieces.
