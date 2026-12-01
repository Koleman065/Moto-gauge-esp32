# Mount: Elecrow 1.28" rotary gauge -> RAM 1" ball (2-hole diamond base)

Files
- `gauge_mount.stl` / `.3mf`  - the mount, already oriented for printing (back plate on the bed)
- `fit_test_collar.stl` / `.3mf` - the top 18 mm of the mount (grip, lips, channel, clamp); print this first
- `preview.png`, `lip_detail.png` - rendered views
- `mount_source.js` - the parametric model (JSCAD); every dimension is in the `P` block at the top

## What it is
A cup that grips the fixed rear body of the gauge, with a hollow chamber behind it for the wiring
and a panel-mount USB-C socket. Directions below are as the rider sees the gauge.

- Right side: a channel for the gauge's side-entry power plug, flanked by two clamp legs.
  One M3 bolt across the legs pinches the cup onto the gauge. The clamp sits at the top of
  the cup, level with the recess behind the knob.
- Two retaining lips, one either side of the channel, hook over the shoulder of the rear body
  into that recess, so the gauge is held positively and not just by friction.
- Underside: flat face with a D-shaped hole for the USB-C socket (M11 thread), plus a 2.6 mm drain hole.
- Back: flat diamond pad, two M5 holes 48.6 mm (1.912") apart, with side-entry slots for M5 nuts.
- Inside: a step the gauge's back rests on, so pushing the knob can't push the gauge through.

## Hardware
- 1x M3 x 20 socket-head screw + M3 nut (clamp)
- 2x M5 x 16 screws + M5 nuts (RAM base; plain or nyloc nuts both fit the slots)
- USB-C panel socket, M11 x 1.0, with its nut
- The MX1.25 4-pin cable that came with the gauge (cut off the USB-A end)

## Printing
- PETG or ASA. Not PLA: it softens in a hot, sunlit cockpit.
- 0.2 mm layers, 4 walls, 30-40 % infill, no supports, as oriented.

## Assembly
1. Slide an M5 nut into each slot at the tips of the back flange. Bolt the RAM diamond base on.
2. Fit the USB-C socket from outside into the D-hole, nut on the inside.
3. Wiring: socket red -> the gauge cable's 5V wire, socket black -> its GND wire. Leave D+ and D- unconnected.
   Check the wire order against the labels printed on the back of the gauge (5V, D-, D+, GND).
4. Plug the cable into the gauge. With the M3 bolt out, lower the gauge into the cup with the
   plug in the channel: put the side opposite the channel in first, then press the channel side
   down. The two lips spring out and click over the shoulder; its back then sits on the step.
   If it is stiff, spread the legs slightly with a flat screwdriver in the gap.
5. M3 bolt through the legs into the nut; tighten until the gauge can't be turned by hand. Don't overtighten.
6. Check the knob still turns and pushes freely with nothing rubbing.

To remove the gauge: take the bolt out and spread the legs with a screwdriver while lifting that side.

## Dimensions this was designed to (check with the test collar)
| What                                          | Value used | Source |
|-----------------------------------------------|-----------|--------|
| Rear face to the recess                       | 11.25 mm  | measured |
| Recess width (rear body to knob)              | 5.4 mm    | measured |
| Rear body diameter                            | 46.0 mm (bore is 46.5) | measured |
| Recess diameter                               | 43.6 mm, so 1.2 mm deep per side; lips reach in 1.0 and clear its floor by 0.2 when clamped | measured |
| Top of mount to knob                          | 1.0 mm gap (the knob only turns; the screen is what clicks) | chosen |
| Lips                                          | 4 mm tall, 0.35 mm above the shoulder, 15-52 degrees either side of the channel | chosen |
| Step the gauge sits on                        | inner diameter 42.6 mm | Elecrow 3D model |
| Power plug position                           | right side, seen from the front with the screen upright | photo |
| Chamber depth behind the gauge                | 21 mm | chosen |
| Overall                                       | about 70 x 53 x 42 mm, ~37 cm3 of plastic | |

## Notes
- The socket only carries power, so firmware updates over USB mean lifting the gauge out and
  using the original cable.
- Set the LM2596 to 5.0-5.2 V and check it with a meter before connecting the gauge.
- Not waterproof: rain can get past the knob and down the plug channel. The drain hole lets it out.
