TPU PLUGS FOR THE MOTO GAUGE v3 HOUSING (millimetres)
=====================================================
They close the three connector openings (TF slot, UART USB-C, USB-C) and the two M2 screw recesses on the outside of the back wall.
Made by the same mesh builder as the v3 housing, from moto_gauge_enclosure_v3.scad (modules plug_local, plug_print, screw_covers).
Each plug was checked against the housing mesh: the only overlap is the intended press-fit interference (TF 15 mm3, USB-C 55 mm3).
NOT test-printed.

FILE                                    PRINT SIZE (mm)     NOTES
moto_gauge_tpu_plug_tf.stl              19.0 x 8.2 x 10.4   Print 1. Short body so a TF card that sticks out still clears it.
moto_gauge_tpu_plug_uart.stl            21.0 x 12.7 x 15.9  Print 1.
moto_gauge_tpu_plug_usbc.stl            21.0 x 12.7 x 15.9  Print 1.
moto_gauge_tpu_screw_covers.stl         17.0 x 7.0 x 0.8    Two flat discs (7 mm, 0.8 thick, 0.25 mm dimple underneath for the screw head).

HOW THEY WORK
- The body is 0.25 mm wider and 0.1 mm taller per side than the opening, so soft TPU squeezes in and seals. A smaller nose guides it in.
- A 1.2 mm flange, curved to the housing cylinder, covers the opening edge. It is 3 mm wider than the opening, which still fits the
  gaps in the visor ring (they leave 0.5 mm each side). The 5 mm knob on the outside is the pull handle.
- Push the plug in from the outside until the flange sits flat. A thin bead of silicone on the flange edge makes it fully waterproof.
- The screw covers stick over the heads of the two M2 screws on the outside of the back wall (studs C and D) with a dot of CA glue or silicone.
  (Studs A and B are inside the closed power bay and need no cover.)
- The 12.5 mm cable hole is closed by the PG7 gland. If you would rather use a TPU grommet, tell me the cable diameter.

PRINT SETTINGS (TPU 95A)
- Direct-drive extruder, 0.2 mm layers, 3 walls or 100 % infill, 20-30 mm/s, no supports.
- Orientation is already set: nose down on the bed, knob up.
- If a plug is too tight, scale it to 98 % in X/Y (or lower plug_i in the .scad); if it is loose, raise plug_i to 0.35 and re-export.
