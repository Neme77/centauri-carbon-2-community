// Klipper's SCREWS_TILT_CALCULATE (klippy/extras/screws_tilt_adjust.py, probe_finalize) on the four measured screw heights:
// the same thread table, the same base screw rules (the first screw, or with DIRECTION the lowest/highest one), the same
// sign rule and the same "01:20" notation (a full turn and minutes of a turn). No imports: it is tested on its own
// (preview/test-screw-tilt.mjs).

export const TILT_THREADS = ['CW-M3', 'CCW-M3', 'CW-M4', 'CCW-M4', 'CW-M5', 'CCW-M5', 'CW-M6', 'CCW-M6'] as const
export type TiltThread = (typeof TILT_THREADS)[number]
// Klipper's DIRECTION: 'none' takes the first screw as the base, 'CW' or 'CCW' pick the base so that every turn goes that way.
export const TILT_DIRECTIONS = ['none', 'CW', 'CCW'] as const
export type TiltDirection = (typeof TILT_DIRECTIONS)[number]

// COSMOS (OpenCentauri) configures the Centauri Carbon 2 with screw_thread CCW-M4: that is the default here.
export const TILT_DEFAULT_THREAD: TiltThread = 'CCW-M4'
export const parseTiltThread = (v: unknown): TiltThread =>
  (TILT_THREADS as readonly unknown[]).includes(v) ? (v as TiltThread) : TILT_DEFAULT_THREAD
export const parseTiltDirection = (v: unknown): TiltDirection => (v === 'CW' || v === 'CCW' ? v : 'none')

// mm of bed height per full turn of the screw (Klipper's threads_factor).
const PITCH_MM: Record<string, number> = { M3: 0.5, M4: 0.7, M5: 0.8, M6: 1.0 }
export const tiltPitch = (thread: TiltThread) => PITCH_MM[thread.slice(-2)] ?? 0.5
const isClockwiseThread = (thread: TiltThread) => thread.startsWith('CW-')

// Python's round(): an exact half goes to the even number (4.5 is 4, 5.5 is 6), Math.round always goes up. Klipper rounds
// the minutes of a turn with Python's round, so the two differ by a minute exactly at 0.0375 mm on an M3 screw and the like.
const roundHalfEven = (x: number) => {
  const low = Math.floor(x)
  const rest = x - low
  return rest < 0.5 ? low : rest > 0.5 ? low + 1 : low % 2 === 0 ? low : low + 1
}

export type TiltRow = {
  index: number
  z: number
  base: boolean
  // The way to turn the screw; the base screw has none to turn, Klipper still reports the sign of its thread.
  sign: 'CW' | 'CCW'
  turns: number
  minutes: number
}

// z: the heights of the screws in the order of the screws (the first one is the base without DIRECTION), in mm.
export function tiltCalculate(z: number[], thread: TiltThread, direction: TiltDirection = 'none'): TiltRow[] {
  const clockwise = isClockwiseThread(thread)
  let base = 0
  if (direction !== 'none') {
    // Lowest or highest screw is the base, so that every other screw is turned in the asked direction.
    const useMax = (clockwise && direction === 'CW') || (!clockwise && direction === 'CCW')
    z.forEach((v, i) => {
      if (useMax ? v > z[base] : v < z[base]) base = i
    })
  }
  const pitch = tiltPitch(thread)
  return z.map((height, index) => {
    if (index === base) return { index, z: height, base: true, sign: clockwise ? 'CW' : 'CCW', turns: 0, minutes: 0 }
    const diff = z[base] - height
    const adjust = Math.abs(diff) < 0.001 ? 0 : diff / pitch
    const sign = clockwise ? (adjust >= 0 ? 'CW' : 'CCW') : adjust >= 0 ? 'CCW' : 'CW'
    const size = Math.abs(adjust)
    let turns = Math.trunc(size)
    // Klipper can print "01:60"; the minutes are carried over into the turns here.
    let minutes = roundHalfEven((size - turns) * 60)
    if (minutes === 60) {
      turns += 1
      minutes = 0
    }
    return { index, z: height, base: false, sign, turns, minutes }
  })
}

export const tiltAdjust = (row: TiltRow) =>
  `${row.sign} ${String(row.turns).padStart(2, '0')}:${String(row.minutes).padStart(2, '0')}`

// The screws in the order of the corner measurement (lib/screws SCREW_CORNERS): Klipper's screw1 to screw4.
export const TILT_SCREWS = [
  { id: 'FL', name: 'front left screw', x: 27.9, y: 25.95 },
  { id: 'FR', name: 'front right screw', x: 227.15, y: 25.95 },
  { id: 'RR', name: 'rear right screw', x: 227.15, y: 225.5 },
  { id: 'RL', name: 'rear left screw', x: 27.9, y: 225.5 },
] as const

// The lines SCREWS_TILT_CALCULATE writes to the console, for copying into a report.
export function tiltReport(rows: TiltRow[]): string {
  const lines = ['01:20 means 1 full turn and 20 minutes, CW=clockwise, CCW=counter-clockwise']
  for (const row of rows) {
    const screw = TILT_SCREWS[row.index]
    const head = `${screw.name}${row.base ? ' (base)' : ''} : x=${screw.x.toFixed(1)}, y=${screw.y.toFixed(1)}, z=${row.z.toFixed(5)}`
    lines.push(row.base ? head : `${head} : adjust ${tiltAdjust(row)}`)
  }
  return lines.join('\n')
}
