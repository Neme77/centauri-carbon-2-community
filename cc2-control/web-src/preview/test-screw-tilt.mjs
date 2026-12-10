import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'

// "Simple Screw Tilt Calculate" (Bed levelling, tab Simple screw tilt) turns the four screw heights into Klipper's
// "adjust CW 01:15". The golden cases were produced by running Klipper's own probe_finalize (klippy/extras/screws_tilt_adjust.py)
// on random heights, for every thread and every DIRECTION.
const { tiltCalculate, tiltAdjust, tiltPitch, parseTiltThread, parseTiltDirection, tiltReport } = await import('../src/lib/screws-tilt.ts')
const golden = JSON.parse(readFileSync(new URL('./screw-tilt-golden.json', import.meta.url), 'utf8'))
assert.ok(golden.cases.length >= 40, 'enough golden cases')
// Klipper rounds the minutes with Python's round(): an exact half goes to the even minute.
assert.equal(tiltAdjust(tiltCalculate([0, -0.0375, 0, 0], 'CW-M3')[1]), 'CW 00:04', '4.5 minutes is 4, not 5')
assert.equal(tiltAdjust(tiltCalculate([0, -0.0125, 0, 0], 'CW-M3')[1]), 'CW 00:02', '1.5 minutes is 2')
const text = row => (row.base ? 'base' : tiltAdjust(row))
for (const c of golden.cases) {
  const rows = tiltCalculate(c.z, c.thread, c.direction)
  assert.deepEqual(rows.map(text), c.rows, `${c.thread} ${c.direction} ${c.z.join(',')}`)
}
// The base screw reports no turn; the first screw is the base without a direction.
const flat = tiltCalculate([-0.1, -0.1, -0.1, -0.1], 'CCW-M4')
assert.equal(flat[0].base, true)
assert.deepEqual(flat.slice(1).map(tiltAdjust), ['CCW 00:00', 'CCW 00:00', 'CCW 00:00'], 'level bed: nothing to turn')
// One full pitch of height is one full turn: 0.7 mm on an M4 screw.
assert.equal(tiltPitch('CCW-M4'), 0.7)
assert.equal(tiltAdjust(tiltCalculate([0, 0.7, 0, 0], 'CCW-M4')[1]), 'CW 01:00', 'higher by one pitch: one turn, CCW-M4 turns it clockwise')
assert.equal(tiltAdjust(tiltCalculate([0, 0.7, 0, 0], 'CW-M4')[1]), 'CCW 01:00', 'the other thread turns the way around')
// Klipper can print 01:60 for 0.9917 of a turn; here the minutes carry over into the turns.
assert.equal(tiltAdjust(tiltCalculate([0, 0.7 * 1.9999, 0, 0], 'CW-M4')[1]), 'CCW 02:00')
// DIRECTION: every turn goes the asked way, whatever the heights are.
const wavy = [0.05, -0.08, 0.12, -0.02]
for (const thread of ['CW-M4', 'CCW-M4']) {
  for (const direction of ['CW', 'CCW']) {
    const turns = tiltCalculate(wavy, thread, direction).filter(r => !r.base)
    assert.ok(turns.every(r => r.sign === direction || (r.turns === 0 && r.minutes === 0)), `${thread} ${direction}: all turns ${direction}`)
  }
}
assert.equal(parseTiltThread('nonsense'), 'CCW-M4')
assert.equal(parseTiltDirection('nonsense'), 'none')
assert.match(tiltReport(tiltCalculate([0, 0.7, 0, 0], 'CCW-M4')), /^01:20 means 1 full turn and 20 minutes, CW=clockwise, CCW=counter-clockwise\nfront left screw \(base\) : x=27\.9, y=25\.9, z=0\.00000\nfront right screw : x=227\.2, y=25\.9, z=0\.70000 : adjust CW 01:00/m)
console.log(`PASS screw tilt matches Klipper on ${golden.cases.length} golden cases, directions, carry and report`)
