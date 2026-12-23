import { t } from '@/lib/i18n'
import { BED_SIZE } from '@/lib/object-layout'
import { SCREW_CORNERS } from '@/lib/screws'
import { type TiltRow, tiltAdjust } from '@/lib/screws-tilt'

// The bed seen from above, to scale (256 x 256 mm, front edge at the bottom), with the four screws at their real positions
// and the numbers 1-4 of lib/screws SCREW_CORNERS (Klipper's screw1..screw4, the order of the measurement). After a
// measurement each screw gets a round arrow in the way to turn it; the stronger the colour, the more there is to turn.

// A full turn or more is the strongest colour; the faintest still reads on the bed.
export const tiltStrength = (row: TiltRow) => Math.min(1, row.turns + row.minutes / 60)
export const tiltOpacity = (row: TiltRow) => 0.35 + 0.65 * tiltStrength(row)

const SCREW_R = 11
const ARROW_R = 19
// The arc of the arrow, clockwise on the screen (y grows downwards): from 10 o'clock round to 8 o'clock.
const FROM = (-150 * Math.PI) / 180
const TO = (120 * Math.PI) / 180

// A round arrow around (0, 0), clockwise; the counter-clockwise one is its mirror image.
export function ArcArrow({ r, width }: { r: number; width: number }) {
  const p = (a: number) => [r * Math.cos(a), r * Math.sin(a)] as const
  const [x0, y0] = p(FROM)
  const [x1, y1] = p(TO)
  // The head points along the tangent at the end of the arc.
  const tx = -Math.sin(TO),
    ty = Math.cos(TO),
    nx = Math.cos(TO),
    ny = Math.sin(TO),
    h = width * 2.6
  const head = [
    [x1 + tx * h, y1 + ty * h],
    [x1 + nx * h * 0.8, y1 + ny * h * 0.8],
    [x1 - nx * h * 0.8, y1 - ny * h * 0.8],
  ]
  return (
    <>
      <path
        d={`M${x0.toFixed(2)} ${y0.toFixed(2)}A${r} ${r} 0 1 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`}
        fill="none"
        stroke="currentColor"
        stroke-width={width}
        stroke-linecap="round"
      />
      <polygon points={head.map(([x, y]) => `${x.toFixed(2)},${y.toFixed(2)}`).join(' ')} fill="currentColor" />
    </>
  )
}

// The small arrow of a result tile: the same arrow at icon size.
export const TurnIcon = ({ row }: { row: TiltRow }) => (
  <svg
    viewBox="-12 -12 24 24"
    class="size-6 shrink-0 text-cyan"
    style={{ opacity: tiltOpacity(row) }}
    aria-hidden="true"
    data-turn={row.sign}
  >
    <g transform={row.sign === 'CCW' ? 'scale(-1 1)' : undefined}>
      <ArcArrow r={8} width={2} />
    </g>
  </svg>
)

export function TiltBedMap({ rows }: { rows: TiltRow[] | null }) {
  const margin = ARROW_R + 6
  return (
    <figure class="m-0 w-full max-w-72" data-testid="tilt-bed-map">
      <svg
        role="img"
        aria-label={t('tilt.map_label')}
        viewBox={`${-margin} ${-margin} ${BED_SIZE + 2 * margin} ${BED_SIZE + 2 * margin}`}
        class="block aspect-square w-full"
      >
        <rect
          x="0"
          y="0"
          width={BED_SIZE}
          height={BED_SIZE}
          rx="10"
          fill="var(--well)"
          stroke="var(--edge)"
          stroke-width="1.5"
        />
        {/* A light grid every 50 mm, as on the bed map of the print page. */}
        {[50, 100, 150, 200].map(v => (
          <g key={v} stroke="var(--well-fg)" stroke-opacity="0.08" stroke-width="0.8">
            <line x1={v} y1="0" x2={v} y2={BED_SIZE} />
            <line x1="0" y1={v} x2={BED_SIZE} y2={v} />
          </g>
        ))}
        {/* The front edge: where the operator stands. */}
        <line
          x1="40"
          y1={BED_SIZE - 0.75}
          x2={BED_SIZE - 40}
          y2={BED_SIZE - 0.75}
          stroke="var(--cyan)"
          stroke-width="3"
          stroke-linecap="round"
        />
        {SCREW_CORNERS.map((c, index) => {
          const row = rows?.[index]
          const x = c.x,
            y = BED_SIZE - c.y
          const base = row?.base === true
          const turn = row && !base && (row.turns > 0 || row.minutes > 0)
          // The label goes towards the middle of the bed, so it never leaves the drawing.
          const below = y < BED_SIZE / 2
          return (
            <g key={c.id} data-screw-map={c.id} data-screw-turn={row ? (base ? 'base' : tiltAdjust(row)) : ''}>
              <title>{row ? `${c.n}: ${base ? t('tilt.base') : tiltAdjust(row)}` : c.n}</title>
              {turn && (
                <g
                  transform={`translate(${x} ${y})${row.sign === 'CCW' ? ' scale(-1 1)' : ''}`}
                  style={{ color: 'var(--cyan)', opacity: tiltOpacity(row) }}
                >
                  <ArcArrow r={ARROW_R} width={3} />
                </g>
              )}
              <circle
                cx={x}
                cy={y}
                r={SCREW_R}
                fill={base ? 'var(--cyan)' : 'var(--well)'}
                stroke={base ? 'var(--cyan)' : 'var(--well-fg)'}
                stroke-opacity={base ? 1 : 0.7}
                stroke-width="2"
              />
              <text
                x={x}
                y={y + 4.6}
                text-anchor="middle"
                font-size="13"
                font-weight="600"
                fill={base ? 'var(--well)' : 'var(--well-fg)'}
              >
                {c.n}
              </text>
              {row && (
                <text
                  x={x < BED_SIZE / 2 ? x + 2 : x - 2}
                  y={below ? y + ARROW_R + 17 : y - ARROW_R - 9}
                  text-anchor={x < BED_SIZE / 2 ? 'start' : 'end'}
                  font-size="12"
                  font-weight="600"
                  fill={base ? 'var(--cyan)' : 'var(--well-fg)'}
                >
                  {base ? t('tilt.base') : tiltAdjust(row)}
                </text>
              )}
            </g>
          )
        })}
      </svg>
      <figcaption class="mt-1.5 text-center text-xs text-muted">{t('bed.top_view_front_edge_at_bottom')}</figcaption>
    </figure>
  )
}
