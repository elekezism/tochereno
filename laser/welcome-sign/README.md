# "Welcome to My Oasis" sign – laser files

| File | Use |
|---|---|
| `welcome-to-my-oasis.svg` | Main file (LightBurn, xTool, Glowforge, Inkscape). Units mm, 1:1. |
| `welcome-to-my-oasis.dxf` | Same design for RDWorks / LaserCAD / CAD (units mm). |
| `preview.png` | How the finished sign looks. |
| `generate.py` | Builds the files (needs `../my-oasis-stake/generate.py` and Dancing Script 700 font). |

**Size:** 300 × 250 mm, landscape. **Material:** 5 mm basswood or birch, natural/light wood.

## Layers
- **ENGRAVE** – black fill: frame, text, lotus flowers, scrolls, vines, hearts, cacti. All shapes are merged, so Fill mode leaves no holes. Text is already converted to outlines.
- **CUT** – red 0.1 mm hairline: 300 × 250 rectangle. Run **after** engraving. Turn this layer off if you use a blank that's already cut to size.

## Starting settings (test on scrap first)
| Laser | Engrave (Fill) | Cut 5 mm basswood |
|---|---|---|
| 10–20 W diode | 3000 mm/min, 50–60 %, 0.1 mm interval | 150 mm/min, 100 %, 3–4 passes |
| 40–60 W CO₂ | 300 mm/s, 20 %, 0.1 mm interval | 8–10 mm/s, 65 %, 1 pass |

Engraving the whole sign takes a while because it spans 280 mm. Bi-directional fill with scan offset calibrated speeds it up.
