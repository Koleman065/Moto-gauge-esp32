// Enclosure for the LM2596 buck module with display (57 x 36 x 14 mm board).
// Units: mm. Origin is the inside corner of the cavity floor at the IN end.
// X runs along the board (IN end at low X, OUT end at high X), Z is up.
const m = require('./jscad/packages/modeling/src/index.js')
const { cylinder, cuboid, polygon } = m.primitives
const { union, subtract, intersect } = m.booleans
const { translate, rotateX, rotateY, rotateZ } = m.transforms
const { extrudeLinear } = m.extrusions

const P = {
  boardL: 57, boardW: 36, boardT: 1.6,
  boardFit: 0.4,        // clearance each side of the board
  standoff: 3.0,        // room under the board for solder joints
  partsAbove: 12.4,     // tallest part above the board (14 mm overall, from the listing)
  headroom: 1.5,
  gapIn: 9,             // space between the IN end of the board and the wall
  gapOut: 10,           // space past the OUT end of the board for the leads to curl into the terminals
  // bump-out on the side wall at the OUT end: holds the USB-C socket, alongside the output terminals
  bumpLen: 18,          // along the box: room for the socket's nut (16.2 mm across corners)
  bumpDepth: 13,        // sideways: socket body behind the panel (11.5 mm) plus a little
  bumpWall: 3.0,        // the wall the socket clamps onto
  wall: 2.4, endWall: 2.4, floor: 2.0, lid: 3.0,
  // optional frame cradle under the box (a 90-degree V channel running lengthwise). 0 = flat bottom.
  cradleH: 0, vDepth: 7,
  // input wire slot (IN end wall)
  wireW: 6.0, wireZ: 12.0,
  // USB-C panel socket (M11 x 1.0, D-hole 11.1 with a flat) in the bump-out's outer wall
  usbHole: 11.4, usbFlat: 5.15,
  // zip ties
  tieW: 5.5, tieDepth: 1.2, tieInset: 12,
  // lid
  lipT: 1.6, lipDepth: 2.5, lipFit: 0.2, postR: 2.25, postInset: 3.0, postGap: 0.3,
}
const Lc = P.gapIn + P.boardL + P.gapOut            // cavity length
const Wc = P.boardW + 2 * P.boardFit                // cavity width
const H = P.standoff + P.boardT + P.partsAbove + P.headroom   // cavity height
const zPcbTop = P.standoff + P.boardT
const zBottom = -P.floor - P.cradleH
const usbZ = H / 2
const x0 = -P.endWall, x1 = Lc + P.endWall, y0 = -P.wall, y1 = Wc + P.wall
// bump-out: on the +Y side (the side the OUT terminal block sits on, with IN at low X)
const ux0 = Lc - P.bumpLen, ux1 = Lc, uy1 = Wc + P.bumpDepth, uyOut = uy1 + P.bumpWall, uxc = (ux0 + ux1) / 2
const bx0 = P.gapIn, bx1 = P.gapIn + P.boardL, by0 = P.boardFit, by1 = P.boardFit + P.boardW

const box = (xa, xb, ya, yb, za, zb) => cuboid({ size: [xb - xa, yb - ya, zb - za], center: [(xa + xb) / 2, (ya + yb) / 2, (za + zb) / 2] })
const cylZ = (r, x, y, za, zb, seg = 40) => cylinder({ radius: r, height: zb - za, center: [x, y, (za + zb) / 2], segments: seg })
const cylY = (r, ya, yb, x, z, seg = 64) => translate([x, 0, z], rotateX(Math.PI / 2, cylinder({ radius: r, height: yb - ya, center: [0, 0, -(ya + yb) / 2], segments: seg })))
const cylX = (r, xa, xb, y, z, seg = 64) => translate([0, y, z], rotateY(Math.PI / 2, cylinder({ radius: r, height: xb - xa, center: [0, 0, (xa + xb) / 2], segments: seg })))

function base () {
  let s = union(box(x0, x1, y0, y1, zBottom, H), box(ux0 - P.wall, x1, Wc, uyOut, zBottom, H))
  s = subtract(s, box(0, Lc, 0, Wc, 0, H + 1))
  s = subtract(s, box(ux0, ux1, Wc - 0.01, uy1, 0, H + 1))      // bump-out cavity, open to the main cavity
  const yc = Wc / 2
  if (P.cradleH > 0) {
    // V cradle, open downward. 45-degree faces, so it prints from the bed without support.
    const tri = polygon({ points: [[yc - P.vDepth, zBottom - 0.01], [yc + P.vDepth, zBottom - 0.01], [yc, zBottom + P.vDepth]] })
    s = subtract(s, translate([x0 - 1, 0, 0], rotateZ(Math.PI / 2, rotateX(Math.PI / 2, extrudeLinear({ height: x1 - x0 + 2 }, tri)))))
  }

  // board supports: a pad under each corner plus a low stop at each end so it can't slide
  for (const [cx, sx] of [[bx0, 1], [bx1, -1]]) {
    for (const [cy, sy] of [[by0, 1], [by1, -1]]) {
      const xa = cx, xb = cx + sx * 6, ya = cy - sy * P.boardFit, yb = cy + sy * 6
      s = union(s, box(Math.min(xa, xb), Math.max(xa, xb), Math.min(ya, yb), Math.max(ya, yb), -0.01, P.standoff))
      const fa = cx - sx * 0.3, fb = cx - sx * 2.3
      s = union(s, box(Math.min(fa, fb), Math.max(fa, fb), Math.min(ya, yb), Math.max(ya, yb), -0.01, zPcbTop + 0.6))
    }
  }

  // input wire slot in the IN end wall: U-shaped, open to the top so wires drop in
  s = subtract(s, box(x0 - 1, 1, yc - P.wireW / 2, yc + P.wireW / 2, P.wireZ, H + 1))
  s = subtract(s, cylX(P.wireW / 2, x0 - 1, 1, yc, P.wireZ, 40))

  // USB-C socket: D-shaped hole in the bump-out's outer wall, flat toward the lid
  s = subtract(s, intersect(cylY(P.usbHole / 2, uy1 - 1, uyOut + 1, uxc, usbZ, 72), box(uxc - 8, uxc + 8, uy1 - 2, uyOut + 2, usbZ - 8, usbZ + P.usbFlat)))
  return s
}

function lid () {
  const yc = Wc / 2
  let s = union(box(x0, x1, y0, y1, H, H + P.lid), box(ux0 - P.wall, x1, Wc, uyOut, H, H + P.lid))
  // locating lips along the two long sides
  const f = P.lipFit
  s = union(s, box(1, Lc - 1, f, f + P.lipT, H - P.lipDepth, H + 0.01), box(1, ux0 - 1, Wc - f - P.lipT, Wc - f, H - P.lipDepth, H + 0.01))
  // four posts that hold the board down at its corners
  for (const px of [bx0 + P.postInset, bx1 - P.postInset]) {
    for (const py of [by0 + P.postInset, by1 - P.postInset]) {
      s = union(s, cylZ(P.postR, px, py, zPcbTop + P.postGap, H + 0.01))
    }
  }
  // tongue that closes the top of the wire slot, leaving a round-bottomed hole
  s = union(s, box(x0, 0, yc - P.wireW / 2 + 0.2, yc + P.wireW / 2 - 0.2, P.wireZ + P.wireW / 2, H + 0.01))
  // zip-tie grooves across the top
  // both ties sit on the plain part of the box, clear of the bump-out
  for (const gx of [x0 + P.tieInset, ux0 - P.wall - 5]) {
    s = subtract(s, box(gx - P.tieW / 2, gx + P.tieW / 2, y0 - 1, y1 + 1, H + P.lid - P.tieDepth, H + P.lid + 1))
  }
  return s
}

const fs = require('fs')
function write (geom, file) {
  const g = m.modifiers.generalize({ snap: true, triangulate: true }, geom)
  const tris = []
  for (const p of m.geometries.geom3.toPolygons(g)) { const v = p.vertices; for (let i = 1; i < v.length - 1; i++) tris.push([v[0], v[i], v[i + 1]]) }
  fs.writeFileSync(file, Buffer.from(new Float64Array(tris.flat(2)).buffer))
  const bb = m.measurements.measureBoundingBox(g)
  console.log(file, 'size', bb[1].map((v, i) => (v - bb[0][i]).toFixed(1)).join(' x '), 'volume cm3', (m.measurements.measureVolume(g) / 1000).toFixed(1))
}
// assembled (for the preview) and print-oriented (for the files)
write(base(), 'box/asm_base.f64')
write(lid(), 'box/asm_lid.f64')
write(translate([0, 0, -zBottom], base()), 'box/lm2596_box_base.f64')
write(translate([0, uyOut, H + P.lid], rotateX(Math.PI, lid())), 'box/lm2596_box_lid.f64')
console.log(JSON.stringify({ Lc, Wc, H, ux0, uxc, bx1, outer: [x1 - x0, y1 - y0, H + P.lid - zBottom], widthAtBump: uyOut - y0 }))
