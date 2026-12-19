import { useRef, useState } from 'preact/hooks'
import { Card, CardHead } from '@/components/ui/card'
import { Button } from '@/components/ui/button'
import { Input, Select } from '@/components/ui/field'
import { Dot } from '@/components/ui/badge'
import { Notice } from '@/components/shared'
import { NumMark } from '@/components/num-mark'
import { TiltBedMap, TurnIcon } from '@/components/tilt-bed-map'
import { control, errText, notify, request } from '@/lib/api'
import { ask } from '@/lib/confirm'
import { type Key, t, tpl } from '@/lib/i18n'
import { usePoll } from '@/lib/poll'
import { tempOk } from '@/lib/plates'
import { SCREW_CORNERS, SCREW_KEYS, SCREW_SETTLE_S, screwValues } from '@/lib/screws'
import {
  parseTiltDirection,
  parseTiltThread,
  TILT_DIRECTIONS,
  TILT_THREADS,
  tiltAdjust,
  tiltCalculate,
  tiltReport,
} from '@/lib/screws-tilt'
import { consoleStatus, refreshConsole, refreshPrinter, screwText } from '@/lib/state'
import { ls } from '@/lib/store'
import { cn } from '@/lib/utils'

const BED_KEY = 'cc2-tilt-bed'
const THREAD_KEY = 'cc2-tilt-thread'
const DIRECTION_KEY = 'cc2-tilt-direction'
// The job is forgotten when the console never reported it busy within this time (the same grace the Bed alignment tab uses).
const FORGET_MS = 15_000
const DIRECTION_LABEL: Record<(typeof TILT_DIRECTIONS)[number], Key> = {
  none: 'tilt.direction_none',
  CW: 'tilt.direction_cw',
  CCW: 'tilt.direction_ccw',
}
// The screws as seen from above: rear row on top, front row at the bottom, like the bed.
const GRID: { index: number; label: Key }[] = [
  { index: 3, label: 'bed.corner_rear_left' },
  { index: 2, label: 'bed.corner_rear_right' },
  { index: 0, label: 'bed.corner_front_left' },
  { index: 1, label: 'bed.corner_front_right' },
]

// "Simple Screw Tilt Calculate": Klipper's SCREWS_TILT_CALCULATE next to the full screw tools of Bed alignment. It uses the
// existing four-corner measurement (`screws:measure`, the same one as "Measure only (quick)") and turns its four heights
// into one "adjust CW 01:15" per screw (lib/screws-tilt).
export const SimpleTilt = () => {
  const [bed, setBed] = useState(() => ls.get(BED_KEY) || '60')
  const [thread, setThread] = useState(() => parseTiltThread(ls.get(THREAD_KEY)))
  const [direction, setDirection] = useState(() => parseTiltDirection(ls.get(DIRECTION_KEY)))
  const [pending, setPending] = useState(false)
  const job = useRef({ at: 0, sawBusy: false })
  const [failed, setFailed] = useState(false)
  const sending = useRef(false)
  const state = consoleStatus.use()
  const text = screwText.use().text
  const values = screwValues(text)
  const rows = values
    ? tiltCalculate(
        SCREW_KEYS.map(k => values[k]),
        thread,
        direction
      )
    : null
  const running = pending || state.busy

  // The measurement runs on the printer: look closely while it does, slowly otherwise (any other page may start one).
  usePoll(
    async () => {
      await refreshConsole()
      const now = consoleStatus.get(),
        j = job.current
      if (!pending) return
      if (now.busy) j.sawBusy = true
      else if (j.sawBusy || performance.now() - j.at > FORGET_MS) {
        setPending(false)
        setFailed(j.sawBusy && now.completed && !now.success)
      }
    },
    running ? 2500 : 20000
  )

  const start = async () => {
    if (sending.current || running) return
    if (!tempOk(bed)) return notify(t('common.invalid_bed_temperature'), 'error')
    sending.current = true
    try {
      const target = Number(bed)
      const action = target === 60 ? 'screws:measure' : `screws:measure:${target}`
      const question = tpl('bed.start_the_four_screw_load_cell', { temp: String(target), seconds: SCREW_SETTLE_S })
      // Cancelling the question must leave the last measurement on show: nothing is cleared before the answer.
      if (!(await ask(question))) return
      // The earlier result goes away when the new measurement is sent (it would otherwise stay on show while the head moves);
      // if the printer refuses the command it comes back.
      const earlier = screwText.get()
      const previous = await request('/api/console')
      screwText.set({ text: '', minGeneration: Number(previous.generation) + 1 })
      if (await control(action)) {
        job.current = { at: performance.now(), sawBusy: false }
        setFailed(false)
        setPending(true)
        await Promise.all([refreshPrinter(), refreshConsole()])
      } else screwText.set(earlier)
    } catch (e) {
      notify(errText(e), 'error')
    } finally {
      sending.current = false
    }
  }

  return (
    <>
      <Card>
        <CardHead icon="target" title="tilt.title" sub="tilt.sub" />
        <div class="flex flex-col gap-3.5 md:flex-row md:items-start">
          {/* The drawing shows the numbered screws from the start; after a measurement it shows the turns too. */}
          <TiltBedMap rows={running ? null : rows} />
          <div class="min-w-0 flex-1">
            <div class="grid gap-3 sm:grid-cols-3">
              <label class="flex flex-col gap-1 text-xs text-muted">
                {t('tilt.bed_temp')}
                <Input
                  inputMode="numeric"
                  value={bed}
                  disabled={running}
                  aria-invalid={!tempOk(bed)}
                  onInput={e => {
                    setBed(e.currentTarget.value)
                    ls.set(BED_KEY, e.currentTarget.value)
                  }}
                />
              </label>
              <label class="flex flex-col gap-1 text-xs text-muted">
                {t('tilt.thread')}
                <Select
                  value={thread}
                  onChange={e => {
                    const next = parseTiltThread(e.currentTarget.value)
                    setThread(next)
                    ls.set(THREAD_KEY, next)
                  }}
                >
                  {TILT_THREADS.map(x => (
                    <option key={x} value={x}>
                      {x}
                    </option>
                  ))}
                </Select>
              </label>
              <label class="flex flex-col gap-1 text-xs text-muted">
                {t('tilt.direction')}
                <Select
                  value={direction}
                  onChange={e => {
                    const next = parseTiltDirection(e.currentTarget.value)
                    setDirection(next)
                    ls.set(DIRECTION_KEY, next)
                  }}
                >
                  {TILT_DIRECTIONS.map(x => (
                    <option key={x} value={x}>
                      {t(DIRECTION_LABEL[x])}
                    </option>
                  ))}
                </Select>
              </label>
            </div>
            <div class="mt-3 flex flex-wrap items-center gap-2.5">
              <Button variant="primary" disabled={running || !tempOk(bed)} onClick={() => void start()}>
                {t(rows ? 'tilt.run_again' : 'tilt.run')}
              </Button>
              {running && (
                <span class="flex items-center gap-2 text-xs text-muted" role="status">
                  <Dot c="blue" />
                  {t('tilt.measuring')}
                </span>
              )}
            </div>
            <Notice>{t('tilt.thread_note')}</Notice>
            {failed && !running && <Notice>{t('tilt.failed')}</Notice>}
          </div>
        </div>
      </Card>
      {rows && !running && (
        <Card class="mt-3.5">
          <CardHead icon="grid" title="tilt.result" />
          <div class="grid max-w-md grid-cols-2 gap-2" data-testid="tilt-grid">
            {GRID.map(({ index, label }) => {
              const row = rows[index]
              return (
                <div
                  key={index}
                  data-screw={row.base ? 'base' : tiltAdjust(row)}
                  class={cn('rounded-md border bg-field px-3 py-2.5', row.base ? 'border-cyan' : 'border-edge')}
                >
                  <div class="flex items-center gap-2 text-xs text-muted">
                    <NumMark n={SCREW_CORNERS[index].n} picked={row.base} />
                    {t(label)}
                  </div>
                  <div class="mt-1 flex items-center gap-2 text-lg font-semibold tabular-nums">
                    {!row.base && (row.turns > 0 || row.minutes > 0) && <TurnIcon row={row} />}
                    {row.base ? t('tilt.base') : tiltAdjust(row)}
                  </div>
                  <div class="text-xs text-muted tabular-nums">z={row.z.toFixed(5)}</div>
                </div>
              )
            })}
          </div>
          <p class="mt-3 text-xs text-muted">{t('tilt.read_note')}</p>
          <pre
            class="mt-3 overflow-x-auto rounded-md border border-edge bg-field/60 p-2.5 text-xs"
            data-testid="tilt-report"
          >
            {tiltReport(rows)}
          </pre>
        </Card>
      )}
    </>
  )
}
