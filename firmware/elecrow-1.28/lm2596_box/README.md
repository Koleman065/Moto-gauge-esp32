# Enclosure for the LM2596 buck module (with display)

Files
- `lm2596_box_base.stl` / `.3mf` - the box, oriented for printing (flat bottom on the bed, open side up)
- `lm2596_box_lid.stl` / `.3mf`  - the lid, oriented for printing (top face on the bed, posts up)
- `preview.png` - rendered views
- `box_source.js` - the parametric model (JSCAD); every dimension is in the `P` block at the top

## What it is
A two-piece box, 96 x 42 x 23.5 mm, for the 57 x 36 x 14 mm board.

- IN end: a drop-in slot for the two input wires. The lid closes the top of it, leaving a 6 mm hole.
- OUT end: D-shaped hole for the same M11 USB-C panel socket as the gauge mount, with 24 mm of
  room behind it for the socket body and its leads.
- Inside: the board rests on four corner pads (3 mm clear underneath for the solder joints),
  with low stops at each end. Four posts on the lid press down on the board's corners.
- Lid: two lips locate it along the long sides. It has no screws: the two zip ties that hold the
  box to the frame run in grooves across the lid and keep it shut.
- Underside: flat. (The V-shaped frame cradle was removed to keep the box small; set `cradleH: 8`
  in the source to bring it back.)

## Hardware
- USB-C panel socket, M11 x 1.0, with its nut
- 2 zip ties, up to 4.8 mm wide

## Printing
- PETG or ASA, 0.2 mm layers, 3-4 walls, 20-30 % infill, no supports, as oriented.

## Assembly
1. Fit the USB-C socket from outside into the D-hole at the OUT end, nut on the inside.
2. Screw the socket's red lead into OUT+ and black into OUT-.
3. Lay the input wires in the slot at the IN end; screw them into IN+ and IN-.
4. Lower the board onto the corner pads, IN terminal toward the wire slot.
5. Power it up and set the output to 5.0-5.2 V with the trimmer BEFORE plugging in the gauge.
6. Press the lid on (the tongue goes into the wire slot), then zip-tie the box to the frame
   with the ties in the two lid grooves.

## Dimensions this was designed to
| What                                  | Value used | Source |
|---------------------------------------|-----------|--------|
| Board                                 | 57 x 36 mm, 1.6 mm thick | listing picture |
| Height of parts above the board       | 12.4 mm (14 mm overall) | listing picture |
| Board clearance each side             | 0.4 mm | chosen |
| Inside height                         | 18.5 mm | chosen |
| Space at IN end / OUT end             | 9 mm / 24 mm | chosen |
| Lid hold-down posts                   | 4.5 mm diameter, 3 mm in from each board corner | assumed position of the mounting holes |
| Zip-tie grooves                       | 5.5 mm wide, 20 mm from each end | chosen |

## Notes
- The display and trimmer are covered once the lid is on. Set the voltage first.
- Not waterproof. Mount it with the wire slot facing down or rearward, and seal the slot with a
  dab of silicone if it will see spray.
- The board's size comes from the seller's picture, not a measured board. If yours is a different
  size, change `boardL` / `boardW` in the source.
