// Mount for the Elecrow CrowPanel 1.28" rotary display -> RAM 1" ball, 2-hole diamond base.
// Units: mm. Z is the gauge axis: z = 0 is the gauge's rear face, +z is toward the rider.
// Angles are seen from the front (rider's view): +X = right, +Y = up.
const m = require('./jscad/packages/modeling/src/index.js')
const { cylinder, cuboid, cylinderElliptic, polygon, circle } = m.primitives
const { union, subtract, intersect } = m.booleans
const { translate, rotateX, rotateZ, mirrorY, mirrorX } = m.transforms
const { extrudeLinear } = m.extrusions
const { hull } = m.hulls

// ---------------- parameters ----------------
const P = {
  bodyDia: 46.0,        // fixed rear body of the gauge (measured)
  recessDia: 43.6,      // diameter in the recess behind the knob (measured)
  fit: 0.5,             // diametral clearance before the clamp is tightened
  bodyLen: 11.25,       // rear face to the start of the recess (measured)
  recessW: 5.4,         // width of the recess between the rear body and the knob (measured)
  knobGap: 1.0,         // air left between the top of the mount and the knob (the knob only turns, it does not push in)
  lipDepth: 1.0,        // how far the retaining lips reach into the recess
  lipGap: 0.35,         // air between the body's shoulder and the underside of the lips
  lipFrom: 15, lipTo: 52,   // lips sit on these angles either side of the plug channel (degrees)
  wall: 3.2,
  ledgeDia: 42.6,       // bore behind the gauge; the step is what the gauge's back sits on
  chamber: 21.0,        // depth behind the gauge for wiring + the USB-C socket
  floor: 5.0,           // back plate thickness
  // RAM diamond base
  ramSpacing: 48.6,     // 1.912"
  insertDia: 6.4,       // hole for an M5 heat-set insert (pressed in from the back face)
  insertDepth: 11.0,    // takes inserts up to 9.5 mm long, with room for displaced plastic and the bolt tip
  insertBoss: 6.0,      // radius of solid plastic kept around each insert hole
  earR: 9.5,
  // power connector channel + clamp (at +X = right side seen from the front)
  keyW: 11.0, keyR: 27.6, crown: 1.8, slit: 1.4, keyBottom: -14,
  legT: 5.5, legR: 36.0, legBottom: 4.5, boltX: 32.3, boltUnderTop: 4.4, boltD: 3.5, m3NutAF: 5.7, m3NutH: 2.6,
  // USB-C panel socket (M11 x 1.0, D-shaped hole 11.1 with a flat), pointing down (-Y)
  usbHole: 11.4, usbFlat: 5.15, usbZ: -11.0, usbInner: 18.5, usbPanel: 3.5,
  seg: 120,
}
const Rin = (P.bodyDia + P.fit) / 2
const Rout = Rin + P.wall
const Rled = P.ledgeDia / 2
const zFloorTop = -P.chamber
const zBack = zFloorTop - P.floor
const flangeTop = zBack + 10
const G = P.bodyLen + P.recessW - P.knobGap          // top of the mount
const zLip = P.bodyLen + P.lipGap                   // underside of the retaining lips
const boltZ = G - P.boltUnderTop
// with the clamp closed the bore shrinks to the body; the lips must still clear the recess floor
const lipClear = (P.bodyDia / 2 - P.lipDepth) - P.recessDia / 2
if (lipClear < 0.15) throw new Error('lips would bottom out in the recess: ' + lipClear.toFixed(2))

const cyl = (r, z0, z1, seg = P.seg) => cylinder({ radius: r, height: z1 - z0, center: [0, 0, (z0 + z1) / 2], segments: seg })
const box = (x0, x1, y0, y1, z0, z1) => cuboid({ size: [x1 - x0, y1 - y0, z1 - z0], center: [(x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2] })
// cylinder along Y
const cylY = (r, y0, y1, x, z, seg = 48) => translate([x, 0, z], rotateX(Math.PI / 2, cylinder({ radius: r, height: y1 - y0, center: [0, 0, -(y0 + y1) / 2], segments: seg })))
// polygon given in (x, z), extruded over y0..y1
const ccw = (pts) => {
  let area = 0
  for (let i = 0; i < pts.length; i++) { const [x1, y1] = pts[i], [x2, y2] = pts[(i + 1) % pts.length]; area += x1 * y2 - x2 * y1 }
  return area < 0 ? pts.slice().reverse() : pts
}
const prismXZ = (ptsIn, y0, y1, pts = ccw(ptsIn)) => translate([0, y1, 0], rotateX(Math.PI / 2, extrudeLinear({ height: y1 - y0 }, polygon({ points: pts }))))
// polygon given in (y, z), extruded over x0..x1
const prismYZ = (pts, x0, x1) => rotateZ(Math.PI / 2, prismXZ(pts.map(([y, z]) => [y, z]), -x1, -x0))

function mount () {
  // ---- solid ----
  // diamond-shaped back flange; widened under the clamp block so nothing overhangs it
  const yLeg0 = P.keyW / 2 + P.legT
  const xBlock = P.keyR + P.crown
  const flange2d = hull(circle({ radius: Rout, segments: P.seg }),
    translate([P.ramSpacing / 2, 0], circle({ radius: P.earR, segments: 48 })),
    translate([-P.ramSpacing / 2, 0], circle({ radius: P.earR, segments: 48 })),
    polygon({ points: [[-xBlock, -yLeg0], [xBlock, -yLeg0], [xBlock, yLeg0], [-xBlock, yLeg0]] }))
  const flange = translate([0, 0, zBack], extrudeLinear({ height: flangeTop - zBack }, flange2d))
  const cup = cyl(Rout, zBack, G)
  // clamp block: the channel's outer wall ("crown") plus the two clamp legs, as one solid.
  // The underside slopes at ~45 degrees so it prints without support.
  const xCrown = P.keyR + P.crown
  const yLeg = P.keyW / 2 + P.legT
  const zKnee = P.legBottom - (P.legR - xCrown) * (12.5 / 12)
  const block = prismXZ([[20, flangeTop - 0.5], [xCrown, flangeTop - 0.5], [xCrown, zKnee], [P.legR, P.legBottom], [P.legR, G], [20, G]], -yLeg, yLeg)
  let s = union(flange, cup, block)
  // open the gap between the two legs, outside the crown
  s = subtract(s, box(xCrown, P.legR + 1, -P.keyW / 2, P.keyW / 2, zKnee - 1, G + 1))

  // ---- bores ----
  s = subtract(s, cyl(Rled, zFloorTop, 0.01), cyl(Rin, 0, G + 1))
  // solid bosses around the insert holes, where they pass beside the chamber
  for (const sx of [1, -1]) {
    s = union(s, translate([sx * P.ramSpacing / 2, 0, 0], cyl(P.insertBoss, zFloorTop - 0.5, zBack + P.insertDepth + 1.5, 48)))
  }
  // lead-in chamfer at the mouth
  s = subtract(s, translate([0, 0, G - 0.5], cylinderElliptic({ height: 1.0, startRadius: [Rin, Rin], endRadius: [Rin + 0.8, Rin + 0.8], segments: P.seg })))

  // ---- retaining lips: hook over the body's shoulder into the recess, either side of the channel.
  // They sit where the cup flexes most (next to the gap), so spreading the legs lets the gauge in.
  const lipRing = subtract(cyl(Rin + 0.6, zLip, G), cyl(Rin - P.lipDepth, zLip - 1, G + 1))
  const wedge = (a0, a1) => {
    const r = (d) => [60 * Math.cos(d * Math.PI / 180), 60 * Math.sin(d * Math.PI / 180)]
    return translate([0, 0, zLip - 1], extrudeLinear({ height: G - zLip + 2 }, polygon({ points: ccw([[0, 0], r(a0), r((a0 + a1) / 2), r(a1)]) })))
  }
  const sector = (a0, a1) => intersect(lipRing, wedge(a0, a1))
  let lips = union(sector(P.lipFrom, P.lipTo), sector(-P.lipTo, -P.lipFrom))
  // lead-in on top so the gauge's rear edge cams the lips open on the way in
  lips = subtract(lips, translate([0, 0, G - 0.8], cylinderElliptic({ height: 1.7, startRadius: [Rin - P.lipDepth, Rin - P.lipDepth], endRadius: [Rin + 0.7, Rin + 0.7], segments: P.seg })))
  s = union(s, lips)

  // ---- flat boss for the USB-C socket nut (inside), then the flat on the outside ----
  const yIn = -P.usbInner
  const yOut = yIn - P.usbPanel
  s = union(s, intersect(box(-12, 12, yOut - 0.5, yIn, zFloorTop - 0.01, -1.5), cyl(Rout - 0.5, zFloorTop - 0.01, -1.5)))
  s = subtract(s, prismYZ([[yOut, zBack - 1], [yOut - 9, zBack - 1], [yOut - 9, 5], [yOut, -4]], -17, 17))
  // D-shaped hole, flat toward the front
  s = subtract(s, intersect(cylY(P.usbHole / 2, yOut - 2, yIn + 2, 0, P.usbZ, 72), box(-8, 8, yOut - 3, yIn + 3, P.usbZ - 8, P.usbZ + P.usbFlat)))
  // drain hole at the lowest point of the chamber
  s = subtract(s, cylY(1.3, yOut - 2, yIn + 4, 9.5, zFloorTop + 1.6, 24))

  // ---- power-plug channel, slit and clamp bolt ----
  s = subtract(s, box(17, P.keyR, -P.keyW / 2, P.keyW / 2, P.keyBottom, G + 1))
  s = subtract(s, box(P.keyR - 1, P.keyR + P.crown + 1, -P.slit / 2, P.slit / 2, P.keyBottom, G + 1))
  s = subtract(s, cylY(P.boltD / 2, -yLeg - 1, yLeg + 1, P.boltX, boltZ, 32))
  s = subtract(s, cylY(P.m3NutAF / Math.sqrt(3), -yLeg - 1, -yLeg + P.m3NutH, P.boltX, boltZ, 6))

  // ---- RAM diamond: two holes for M5 heat-set inserts, entered from the back face ----
  for (const sx of [1, -1]) {
    const x = sx * P.ramSpacing / 2
    s = subtract(s, translate([x, 0, 0], cyl(P.insertDia / 2, zBack - 1, zBack + P.insertDepth, 48)))
    // small lead-in so the insert sits square before heating
    s = subtract(s, translate([x, 0, zBack - 0.01 + 0.35], cylinderElliptic({ height: 0.7, startRadius: [P.insertDia / 2 + 0.5, P.insertDia / 2 + 0.5], endRadius: [P.insertDia / 2, P.insertDia / 2], segments: 48 })))
  }
  return s
}

// test piece: the top of the real mount (grip, lips, channel, clamp) without the chamber and flange
function testCollar () {
  return intersect(mount(), box(-60, 60, -60, 60, -2, G + 1))
}

// ---------------- export ----------------
const fs = require('fs')
function writeStl (geom, file) {
  const g = process.env.RAW ? geom : m.modifiers.generalize({ snap: true, triangulate: true }, geom)
  const polys = m.geometries.geom3.toPolygons(g)
  const tris = []
  for (const p of polys) { const v = p.vertices; for (let i = 1; i < v.length - 1; i++) tris.push([v[0], v[i], v[i + 1]]) }
  const buf = Buffer.alloc(84 + tris.length * 50)
  buf.writeUInt32LE(tris.length, 80)
  let o = 84
  for (const t of tris) {
    const [a, b, c] = t
    const u = [b[0] - a[0], b[1] - a[1], b[2] - a[2]], w = [c[0] - a[0], c[1] - a[1], c[2] - a[2]]
    let n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]
    const l = Math.hypot(...n) || 1; n = n.map(x => x / l)
    for (const x of n) { buf.writeFloatLE(x, o); o += 4 }
    for (const p of t) for (const x of p) { buf.writeFloatLE(x, o); o += 4 }
    o += 2
  }
  fs.writeFileSync(file, buf)
  fs.writeFileSync(file.replace('.stl', '.f64'), Buffer.from(new Float64Array(tris.flat(2)).buffer))
  const bb = m.measurements.measureBoundingBox(g)
  console.log(file, 'triangles', tris.length, 'volume cm3', (m.measurements.measureVolume(g) / 1000).toFixed(1),
    'bbox', bb.map(v => v.map(x => x.toFixed(1)).join(',')).join(' .. '))
}
const t0 = Date.now()
// print orientation: back plate on the bed
writeStl(translate([0, 0, -zBack], mount()), 'out/gauge_mount.stl')
writeStl(translate([0, 0, 2], testCollar()), 'out/fit_test_collar.stl')
console.log('lip clearance to recess floor when clamped', lipClear.toFixed(2), 'lip overlap on shoulder', P.lipDepth.toFixed(2), 'of', ((P.bodyDia - P.recessDia) / 2).toFixed(2))
console.log('G', G, 'zLip', zLip, 'boltZ', boltZ, 'Rin', Rin, 'Rout', Rout, 'zBack', zBack, 'flangeTop', flangeTop, 'secs', ((Date.now() - t0) / 1000).toFixed(1))
