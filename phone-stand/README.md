# Sliding phone stand (2 parts)

Based on the hand sketch: base box 2.5" × 3.5" × ¾" (63.5 × 88.9 × 19.05 mm) and an L-shaped slider.
The phone stands in the gap between the box's front lip and the slider's backrest. Slide to fit any phone or case thickness (3 mm up to about 50 mm).

| File | What |
|---|---|
| `part1_base_box.stl` | Base box with an open-bottom channel and a front lip leaning back 12° |
| `part2_slider.stl` | Slider: tongue, backrest leaning back 12°, two Ø6 mm holes (from the "Back" view) |
| `assembly_preview.stl` | Both parts assembled, for viewing only. Don't print this. |
| `build.py` | Parametric source. Edit the numbers at the top, then run `python3 build.py` (needs `manifold3d`, `trimesh`) |

## How it holds position
Each side of the tongue has a flexible arm with a small bump on it. The channel walls have grooves every 4 mm, so the slider clicks into place and the phone's weight can't push it out.

## Printing
- **Orientation:** print both parts as exported, flat side down. No supports needed. The leaning walls overhang only 12°.
- **Box:** the channel roof is a 50 mm bridge. Most printers handle this fine. If yours sags, turn on supports for that one area.
- **Settings:** PLA or PETG, 0.2 mm layers, 3 walls, 15–20 % infill.
- **Fit:** 0.3 mm clearance per side (`CLR`). If the slide is too tight, raise `CLR` to 0.4. If the clicks are too weak, raise `BUMP_OUT` to 0.8.
- Turn on elephant-foot compensation, or lightly deburr the tongue's bottom edge.
