import { ExternalFilament } from './external-filament'
import { BedDrying } from './bed-drying'
import { ExhaustGrille } from './exhaust-grille'
import { CavityFanFloor } from './cavity-fan-floor'
import { CalibrationTools } from './calibration-tools'
import { useEffect, useRef, useState } from 'preact/hooks'
import { ArrowBigDown, ArrowBigLeft, ArrowBigRight, ArrowBigUp, RefreshCw } from 'lucide-preact'
import { Card, CardHead, Page } from '@/components/ui/card'
import { Button } from '@/components/ui/button'
import { Dot, Pip, Tag } from '@/components/ui/badge'
import { Input, Select } from '@/components/ui/field'
import { InfoHint } from '@/components/info-hint'
import { Icon } from '@/components/icons'
import { FanSlider, Notice, Warn } from '@/components/shared'
import { control, errText, notify, post, request } from '@/lib/api'
import { PrintTuning } from '@/components/print-tuning'
import { ask } from '@/lib/confirm'
import { t, tpl } from '@/lib/i18n'
import { store } from '@/lib/store'
import { stateText } from '@/lib/machine'
import { num } from '@/lib/format'
import { NOZZLE_TARGET_MAX } from '@/lib/thermal-limits'
import { calibrationFocus, controlFocus } from '@/lib/quick'
import { usePoll } from '@/lib/poll'
import { presets, printer, refreshPrinter, savePresets, view, zoffset } from '@/lib/state'

const STEPS = [0.1, 1, 10, 30, 50]
const I = { size: 20, strokeWidth: 1 }
const B = { size: 22, strokeWidth: 1 }

const Movement = ({ d, v }: { d: any; v: ReturnType<typeof view> }) => {
  const [step, setStep] = useState(0.1)
  // The printer only reports "Manual homing" on its next poll: lock the buttons meanwhile and pull the state early.
  const [homing, setHoming] = useState(false)
  const [homeOrder, setHomeOrder] = useState<'ALL' | 'YXZ'>('ALL')
  const homeLock = useRef(false)
  const [moving, setMoving] = useState(false)
  const homeDisabled = !v.idle || homing || moving
  const can = (axis: string) => !homeDisabled && v.homed.includes(axis)
  const canZ = (dir: number) => {
    const z = d?.motion?.z
    return can('z') && (step <= 10 || (Number.isFinite(z) && z + dir * step >= 0 && z + dir * step <= 256))
  }
  const move = async (axis: string, dir: number) => {
    if (homeLock.current || (axis === 'Z' ? !canZ(dir) : !can(axis.toLowerCase()))) return
    setMoving(true)
    try {
      await control(`move:${axis}:${dir * step}`)
    } finally {
      setMoving(false)
    }
  }
  const home = async (axis: string) => {
    if (!v.idle || moving || homeLock.current) return
    homeLock.current = true
    setHoming(true)
    if (await control(`home:${axis}`)) {
      setTimeout(refreshPrinter, 400)
      setTimeout(refreshPrinter, 1200)
    }
    setTimeout(() => {
      homeLock.current = false
      setHoming(false)
    }, 1500)
  }
  const pad = 'min-h-11 text-xl'
  return (
    <Card class="cc2-movement">
      <CardHead icon="control" title="control.movement" />
      <label class="mb-2 grid gap-1 text-xs">
        <span class="text-muted">{t('control.home_order')}</span>
        <Select
          value={homeOrder}
          disabled={homeDisabled}
          onChange={e => setHomeOrder(e.currentTarget.value === 'YXZ' ? 'YXZ' : 'ALL')}
        >
          <option value="ALL">{t('control.home_default')}</option>
          <option value="YXZ">Y → X → Z</option>
        </Select>
      </label>
      <p class="mb-2 text-xs text-muted">{t('control.home_order_hint')}</p>
      <Button wide class="min-h-12" disabled={homeDisabled} onClick={() => home(homeOrder)}>
        <Icon n="home" />
        {t('common.home_all')}
      </Button>
      <div class="mt-3 grid grid-cols-3 gap-2.5">
        {['X', 'Y', 'Z'].map(a => (
          <Button key={a} class="min-h-16 flex-col gap-1" disabled={homeDisabled} onClick={() => home(a)}>
            <Icon n="home" class="text-cyan" />
            {t(a === 'X' ? 'common.home_x' : a === 'Y' ? 'common.home_y' : 'common.home_z')}
          </Button>
        ))}
      </div>
      <div class="cc2-motion-pad my-4 grid grid-cols-[1.4fr_.65fr] gap-5 border-t border-edge pt-4">
        <div>
          <div class="mb-2 text-[13px]">{t('control.xy_move')}</div>
          <div class="grid grid-cols-3 gap-1.5">
            <span />
            <Button
              class={pad}
              aria-label={t('control.move_y_positive')}
              disabled={!can('y')}
              onClick={() => move('Y', 1)}
            >
              <ArrowBigUp {...B} />
            </Button>
            <span />
            <Button
              class={pad}
              aria-label={t('control.move_x_negative')}
              disabled={!can('x')}
              onClick={() => move('X', -1)}
            >
              <ArrowBigLeft {...B} />
            </Button>
            <span />
            <Button
              class={pad}
              aria-label={t('control.move_x_positive')}
              disabled={!can('x')}
              onClick={() => move('X', 1)}
            >
              <ArrowBigRight {...B} />
            </Button>
            <span />
            <Button
              class={pad}
              aria-label={t('control.move_y_negative')}
              disabled={!can('y')}
              onClick={() => move('Y', -1)}
            >
              <ArrowBigDown {...B} />
            </Button>
          </div>
        </div>
        <div class="border-l border-edge pl-5">
          <div class="mb-2 text-[13px]">{t('control.z_move')}</div>
          <div class="grid gap-1.5">
            <Button
              class={pad}
              aria-label={t('control.move_z_negative')}
              disabled={!canZ(-1)}
              onClick={() => move('Z', -1)}
            >
              <ArrowBigUp {...B} />
            </Button>
            <Button
              class={pad}
              aria-label={t('control.move_z_positive')}
              disabled={!canZ(1)}
              onClick={() => move('Z', 1)}
            >
              <ArrowBigDown {...B} />
            </Button>
          </div>
        </div>
      </div>
      <div class="cc2-movement-step">
        <small class="text-muted">{t('control.step_size')}</small>
        <div class="my-2 flex gap-2">
          {STEPS.map(s => (
            <Button
              key={s}
              variant={s === step ? 'active' : 'default'}
              class="min-w-0 flex-1 whitespace-nowrap px-1 text-xs"
              onClick={() => setStep(s)}
            >
              {s} mm
            </Button>
          ))}
        </div>
      </div>
      {!(v.idle && ['x', 'y', 'z'].every(a => v.homed.includes(a))) && (
        <Notice>{t('control.motion_requires_homing_commands')}</Notice>
      )}
      <div class="mt-4 border-t border-edge pt-3">
        <small class="text-muted">{t('control.current_position')}</small>
        <div class="my-2 grid grid-cols-3">
          {(['x', 'y', 'z'] as const).map(a => (
            <div key={a}>
              <small class="text-muted">{a.toUpperCase()}</small>
              <strong class="mt-1 block text-[15px]">{v.pos(a)}</strong>
            </div>
          ))}
        </div>
        <small class="text-muted">{t('control.homed_status')}</small>
        <div class="mt-2 grid grid-cols-3">
          {(['x', 'y', 'z'] as const).map(a => {
            const ok = v.homed.includes(a)
            return (
              <small key={a} class={ok ? 'text-cyan' : 'text-muted'}>
                <Pip hollow={!ok} /> {a.toUpperCase()} {t(ok ? 'control.homed' : 'control.not_homed')}
              </small>
            )
          })}
        </div>
      </div>
      <InputShaper d={d} v={v} embedded />
    </Card>
  )
}

const Temperatures = ({ d, v }: { d: any; v: ReturnType<typeof view> }) => {
  const list = presets.use().list
  const canSet = Boolean(d?.connected) && (v.idle || v.printing || v.paused)
  const [nozzle, setNozzle] = useState('0'),
    [bed, setBed] = useState('0'),
    [selected, setSelected] = useState('')
  const seeded = useRef(false)
  // Start from the printer's current targets, so Apply never silently sends 0/0 over a running preheat.
  useEffect(() => {
    if (
      seeded.current ||
      !d?.connected ||
      d.extruder?.target == null ||
      d.heater_bed?.target == null ||
      !Number.isFinite(Number(d.extruder?.target)) ||
      !Number.isFinite(Number(d.heater_bed?.target))
    )
      return
    seeded.current = true
    setNozzle(String(Math.round(Number(d.extruder?.target) || 0)))
    setBed(String(Math.round(Number(d.heater_bed?.target) || 0)))
  }, [d])
  const matches = (p: any) => String(p.nozzle) === nozzle && String(p.bed) === bed
  const active = (list.find(p => p.name === selected && matches(p)) || list.find(matches))?.name || ''
  const apply = async () => {
    if (!canSet || !seeded.current) return
    const n = Number(nozzle),
      b = Number(bed)
    if (
      !nozzle.trim() ||
      !bed.trim() ||
      !Number.isFinite(n) ||
      n < 0 ||
      n > NOZZLE_TARGET_MAX ||
      !Number.isFinite(b) ||
      b < 0 ||
      b > 120
    )
      return notify(t('control.invalid_temperature_target'), 'error')
    await control(`heaters:set:${n}:${b}`)
  }
  return (
    <Card class="cc2-temperatures">
      <CardHead icon="temp" title="common.temperatures" />
      {(
        [
          ['red', 'common.nozzle', d?.extruder, nozzle, setNozzle, NOZZLE_TARGET_MAX],
          ['blue', 'common.heated_bed', d?.heater_bed, bed, setBed, 120],
        ] as const
      ).map(([dot, label, heater, val, set, max]) => (
        <div key={label} class="my-4 flex items-center gap-2.5">
          <Dot c={dot} />
          <span>{t(label)}</span>
          <strong class="ml-auto text-[15px]">
            {num(heater?.temperature)}
            {Number(heater?.target) > 0 ? ` / ${num(heater.target)}` : ''} °C
          </strong>
          <Input
            class="w-18 text-center"
            type="number"
            min="0"
            max={max}
            value={val}
            disabled={!canSet}
            aria-label={tpl('control.name_target', { name: t(label) })}
            onInput={e => set(e.currentTarget.value)}
            onKeyDown={e => e.key === 'Enter' && apply()}
          />
          <small>°C</small>
        </div>
      ))}
      <Button wide disabled={!canSet} onClick={apply}>
        {t('control.apply_targets')}
      </Button>
      {!canSet && <Notice>{t('common.available_when_idle')}</Notice>}
      <div class="mt-4 border-t border-edge pt-3">
        <small class="text-muted">{t('control.temperature_presets')}</small>
        <div class="mt-2">
          <Select
            class="cc2-preheat-presets text-sm"
            aria-label={t('control.temperature_presets')}
            value={active}
            disabled={!canSet || !v.idle}
            onChange={e => {
              const p = list.find(p => p.name === e.currentTarget.value)
              if (p) {
                setSelected(p.name)
                setNozzle(String(p.nozzle))
                setBed(String(p.bed))
                notify(
                  tpl('control.name_targets_nozzle_bed_c_loaded', {
                    name: p.name,
                    nozzle: p.nozzle,
                    bed: p.bed,
                  })
                )
              }
            }}
          >
            <option value="" disabled class="bg-field text-fg">
              {t('control.profile')}
            </option>
            {list.map(p => (
              <option key={p.name} value={p.name} class="bg-field text-fg">
                {p.name} · {p.nozzle}/{p.bed} °C
              </option>
            ))}
          </Select>
        </div>
      </div>
    </Card>
  )
}

const InputShaper = ({ d, v, embedded = false }: { d: any; v: ReturnType<typeof view>; embedded?: boolean }) => {
  const [status, setStatus] = useState<any>(null)
  const [sending, setSending] = useState(false)
  const lock = useRef(false)
  const refresh = async () => {
    try {
      setStatus(await request('/api/console'))
    } catch {
      setStatus(null)
    }
  }
  usePoll(refresh, 3000)
  const idle =
    printer.use().ok &&
    d?.connected &&
    d?.machine?.status === 1 &&
    d?.last_message_age >= 0 &&
    d?.last_message_age <= 15
  const homed = ['x', 'y', 'z'].every(a => v.homed.includes(a))
  const can = idle && homed && status && !status.busy && !sending
  const start = async () => {
    if (!can || lock.current) return
    lock.current = true
    setSending(true)
    try {
      if (!(await ask(t('control.shaper_confirm')))) return
      await post('/api/console/command', 'SHAPER_CALIBRATE')
      await refresh()
      notify(t('common.command_accepted'))
    } catch (e) {
      notify(errText(e), 'error')
    } finally {
      lock.current = false
      setSending(false)
    }
  }
  const own = status?.command === 'SHAPER_CALIBRATE'
  const content = (
    <>
      <CardHead icon="settings" title="control.shaper_title" />
      <p class="mb-3 text-xs text-muted">{t('control.shaper_help')}</p>
      <Button wide disabled={!can} onClick={start}>
        {t('control.shaper_start')}
      </Button>
      {!idle && <Notice>{t('common.available_when_idle')}</Notice>}
      {idle && !homed && !embedded && <Notice>{t('control.motion_requires_homing_commands')}</Notice>}
      {own && (
        <p role="status" class="mt-3 text-xs text-muted">
          {t(
            status.busy
              ? 'control.shaper_running'
              : status.completed && status.success
                ? 'control.shaper_completed'
                : 'control.shaper_check_output'
          )}
        </p>
      )}
      {own && status.output && (
        <pre class="mt-3 max-h-40 overflow-auto whitespace-pre-wrap break-words text-xs">{status.output}</pre>
      )}
    </>
  )
  return embedded ? (
    <div class="cc2-shaper mt-3 border-t border-edge pt-3">{content}</div>
  ) : (
    <Card class="cc2-shaper">{content}</Card>
  )
}

type PidStatus = {
  busy: boolean
  heater: string
  ready: boolean
  failed: boolean
  kp: number | null
  ki: number | null
  kd: number | null
}
const pidStatus = store({ data: null as PidStatus | null, ok: false })
const refreshPid = async () => {
  try {
    pidStatus.set({ data: await request('/api/pid'), ok: true })
  } catch {
    pidStatus.set({ ok: false })
  }
}
const PidCalibration = ({ d }: { d: any }) => {
  usePoll(refreshPid, 3000)
  const { data: status, ok } = pidStatus.use()
  const connected = printer.use().ok
  const [hotend, setHotend] = useState('200'),
    [bed, setBed] = useState('60')
  const [sending, setSending] = useState(false)
  const lock = useRef(false)
  const idle =
    connected && d?.connected && d?.machine?.status === 1 && d?.last_message_age >= 0 && d?.last_message_age <= 15
  const can = idle && ok && !status?.busy && !sending
  const send = async (heater: string, target: string) => {
    if (lock.current || !can) return
    const value = Number(target),
      isHotend = heater === 'extruder'
    if (!target.trim() || !Number.isFinite(value) || value < (isHotend ? 150 : 40) || value > (isHotend ? 300 : 120))
      return notify(t('control.pid_invalid_target'), 'error')
    lock.current = true
    setSending(true)
    try {
      if (
        await control(
          `pid:${heater}:${value}`,
          tpl('control.pid_confirm', { heater: t(isHotend ? 'common.nozzle' : 'common.heated_bed'), target: value })
        )
      )
        await refreshPid()
    } finally {
      lock.current = false
      setSending(false)
    }
  }
  const save = async () => {
    if (lock.current || !can || !status?.ready) return
    lock.current = true
    setSending(true)
    try {
      if (await control('pid:save', t('control.pid_save_confirm'))) await refreshPid()
    } finally {
      lock.current = false
      setSending(false)
    }
  }
  return (
    <Card class="cc2-pid">
      <CardHead icon="temp" title="control.pid_title" />
      {(
        [
          ['extruder', 'common.nozzle', hotend, setHotend, 150, 300],
          ['heater_bed', 'common.heated_bed', bed, setBed, 40, 120],
        ] as const
      ).map(([heater, label, value, set, min, max]) => (
        <div key={heater} class="my-3 grid grid-cols-[minmax(0,1fr)_6rem_auto] items-center gap-2">
          <span>{t(label)}</span>
          <label class="flex items-center gap-1">
            <Input
              type="number"
              min={min}
              max={max}
              value={value}
              disabled={!can}
              aria-label={tpl('control.pid_target', { heater: t(label) })}
              onInput={e => set(e.currentTarget.value)}
            />
            <small>°C</small>
          </label>
          <Button
            disabled={!can}
            onClick={() => send(heater, value)}
            aria-label={tpl('control.pid_start', { heater: t(label) })}
          >
            {t('control.pid_calibrate')}
          </Button>
        </div>
      ))}
      <p role="status" class="text-xs text-muted">
        {t(
          !ok
            ? 'control.pid_unavailable'
            : status?.busy
              ? 'control.pid_running'
              : status?.ready
                ? 'control.pid_completed'
                : status?.failed
                  ? 'control.pid_failed'
                  : 'control.pid_help'
        )}
      </p>
      {ok && status?.ready && (
        <div class="mt-3 rounded border border-edge p-2 text-xs">
          <strong>{t(status.heater === 'extruder' ? 'common.nozzle' : 'common.heated_bed')}</strong>
          <div class="mt-1 grid grid-cols-3 gap-2">
            {(['kp', 'ki', 'kd'] as const).map(k => (
              <span key={k}>
                {k.toUpperCase()} <strong>{status[k] === null ? '—' : status[k].toFixed(3)}</strong>
              </span>
            ))}
          </div>
        </div>
      )}
      <Button wide class="mt-3" disabled={!can || !status?.ready} onClick={save}>
        {t('control.pid_save')}
      </Button>
      {!idle && <Notice>{t('common.available_when_idle')}</Notice>}
    </Card>
  )
}

const dumpReasons = {
  clear: 'control.dump_clear',
  limit: 'control.dump_limit',
  not_idle: 'control.dump_not_idle',
  cold: 'control.dump_cold',
  busy: 'control.dump_busy',
  sensor: 'control.dump_sensor',
  rejected: 'control.dump_rejected',
  cancelled: 'control.dump_cancelled',
  emergency: 'control.dump_emergency',
  recovery: 'control.dump_recovery',
} as const

type DumpStatus = {
  running: boolean
  pushed_mm: number
  reason: keyof typeof dumpReasons | 'none'
  owner?: string
  awaiting_completion?: boolean
}

const Extruder = ({ d, v, link }: { d: any; v: ReturnType<typeof view>; link: ReturnType<typeof printer.use> }) => {
  const [checkingHead, setCheckingHead] = useState(false)
  const head = link.ok ? d?.head_filament : null
  const headTime = new Date(link.headReadAt)
  const checkHead = async () => {
    setCheckingHead(true)
    try {
      await refreshPrinter(true)
    } finally {
      setCheckingHead(false)
    }
  }
  const [len, setLen] = useState('10')
  const [dump, setDump] = useState<DumpStatus>()
  const [changing, setChanging] = useState(false)
  const update = useRef(0)
  const owner = useRef<string>()
  const mounted = useRef(false)
  const cancelOnExit = (token: string) => {
    void request('/api/control', {
      method: 'POST',
      headers: { 'Content-Type': 'text/plain;charset=UTF-8' },
      body: `dump_filament:cancel:${token}`,
      keepalive: true,
    }).catch(() => {})
  }
  useEffect(() => {
    mounted.current = true
    const leave = () => {
      if (owner.current) cancelOnExit(owner.current)
      owner.current = undefined
      update.current++
    }
    window.addEventListener('pagehide', leave)
    return () => {
      mounted.current = false
      window.removeEventListener('pagehide', leave)
      leave()
    }
  }, [])
  usePoll(
    async () => {
      const version = update.current
      const token = owner.current
      let status: DumpStatus
      if (token) {
        try {
          status = await post('/api/control', `dump_filament:heartbeat:${token}`)
        } catch (err) {
          if ((err as { status?: number }).status !== 409) throw err
          status = await request('/api/dump-filament')
          if (version === update.current) owner.current = undefined
        }
      } else {
        status = await request('/api/dump-filament')
      }
      if (version === update.current) {
        if (!status.running) owner.current = undefined
        setDump(status)
      }
    },
    1500,
    { hidden: Boolean(dump?.running && owner.current) }
  )
  const changeDump = async (intent: 'start' | 'cancel' | 'retry') => {
    if (intent === 'start' && !(await ask(t('control.dump_confirm')))) return
    if (!mounted.current) return
    setChanging(true)
    const version = ++update.current
    const token = owner.current
    let action = 'dump_filament'
    if (intent === 'cancel') {
      owner.current = undefined
      action = token ? `dump_filament:cancel:${token}` : 'dump_filament:cancel'
    } else if (intent === 'retry') {
      action = 'dump_filament:retry_completion'
    }
    try {
      const status: DumpStatus = await post('/api/control', action)
      if (!mounted.current || version !== update.current) {
        if (status.owner) cancelOnExit(status.owner)
        return
      }
      owner.current = status.owner
      setDump(status)
    } catch (err) {
      if (mounted.current) notify(tpl('common.rejected_error', { error: errText(err) }), 'error')
    } finally {
      if (version === update.current) update.current++
      if (mounted.current) setChanging(false)
    }
  }
  const temperature = d?.extruder?.temperature
  const hasTemperature = typeof temperature === 'number' && Number.isFinite(temperature)
  const disabledReason =
    v.state === 'Stopping'
      ? t('substate.stopping')
      : v.paused
        ? t('substate.paused')
        : !v.idle
          ? t('common.available_when_idle')
          : !hasTemperature
            ? t('control.extrusion_temperature_unavailable')
            : temperature < 170
              ? tpl('control.extrusion_temperature_low', { temperature: num(temperature) })
              : ''
  const recovery = !!d?.recovery?.dump || dump?.reason === 'recovery'
  const ok = !disabledReason && !dump?.running && !recovery && !changing
  return (
    <Card class="cc2-extruder">
      <CardHead icon="control" title="control.extruder" />
      {disabledReason && (
        <Notice>
          <span>
            {t('control.extrusion_disabled')}
            <br />
            <small>{disabledReason}</small>
          </span>
        </Notice>
      )}
      <div class="mt-4 flex flex-wrap items-center gap-2 text-xs">
        {t('control.length')}{' '}
        <Select
          class="w-16"
          value={len}
          aria-label={t('control.extrusion_length')}
          onChange={e => setLen(e.currentTarget.value)}
        >
          {[5, 10, 25].map(n => (
            <option key={n}>{n}</option>
          ))}
        </Select>{' '}
        mm
      </div>
      <div class="mt-2 flex flex-wrap items-center gap-x-1.5 gap-y-0 text-xs">
        <span>
          {t('control.head_sensor')}{' '}
          <strong aria-live="polite">
            {t(head === true ? 'control.head_present' : head === false ? 'control.head_clear' : 'state.unknown')}
          </strong>
        </span>
        <Button
          class="size-7 min-h-0! px-0! py-0!"
          variant="ghost"
          aria-label={t('control.head_check')}
          title={t('control.head_check')}
          disabled={checkingHead || changing || dump?.running}
          onClick={checkHead}
        >
          <RefreshCw class="size-3.5 shrink-0" aria-hidden="true" />
        </Button>
        {link.headReadAt > 0 && (
          <time class="text-muted whitespace-nowrap" dateTime={headTime.toISOString()}>
            {tpl('control.head_read_at', { time: headTime.toLocaleTimeString() })}
          </time>
        )}
      </div>
      <div class="mt-4 flex flex-wrap items-stretch gap-2">
        <Button class="min-h-14 flex-1 min-w-fit px-1.5!" disabled={!ok} onClick={() => control(`extrude:${len}`)}>
          <ArrowBigUp {...I} />
          {t('control.extrude')}
        </Button>
        <Button
          class="min-h-14 flex-1 min-w-fit px-1.5!"
          disabled={!ok}
          onClick={() => control(`extrude:${-Number(len)}`)}
        >
          <ArrowBigDown {...I} />
          {t('control.retract')}
        </Button>
        <InfoHint
          data-hint="dump"
          text={t('control.dump_hint')}
          label={t('control.dump_help')}
          action={trigger => (
            <Button
              {...trigger}
              class="min-h-14 flex-1 min-w-fit px-1.5!"
              disabled={!ok || !dump}
              onClick={() => changeDump('start')}
            >
              {t('control.dump_start')}
            </Button>
          )}
        />
      </div>
      <div class="mt-2 flex flex-wrap items-center gap-2 empty:hidden">
        {dump?.running && (
          <Button disabled={changing} onClick={() => changeDump('cancel')}>
            {t('common.cancel')}
          </Button>
        )}
        {dump?.reason === 'recovery' && (
          <Button
            disabled={changing || dump.awaiting_completion || d?.recovery?.reboot_pending}
            onClick={() => changeDump('retry')}
          >
            {t('control.dump_retry_completion')}
          </Button>
        )}
        {dump && (dump.running || dump.reason !== 'none') && (
          <span role="status">
            {tpl('control.dump_progress', { mm: dump.pushed_mm })}
            {dump.awaiting_completion && ` ${t('control.pid_running')}`}
            {!dump.running && dump.reason !== 'none' && ` ${t(dumpReasons[dump.reason])}`}
          </span>
        )}
      </div>
    </Card>
  )
}

const ZOffset = () => {
  const { v: off, reference, pending, timedOut } = zoffset.use()
  const lock = useRef(false)
  const [busy, setBusy] = useState(false)
  const send = async (action: string) => {
    if (lock.current || pending || off === null || reference === null) return
    lock.current = true
    setBusy(true)
    try {
      if (await control(action)) zoffset.set({ pending: true })
      await refreshPrinter()
    } finally {
      lock.current = false
      setBusy(false)
    }
  }
  const adjust = (delta: number) => {
    if (off !== null && reference !== null && Math.abs(off + delta - reference) > 0.5001)
      return notify(t('control.session_z_offset_is_limited_to'), 'error')
    return send(`zoffset:adjust:${delta}`)
  }
  const undo = () =>
    off !== null && reference !== null && Math.abs(off - reference) >= 0.0001 && send(`zoffset:undo:${reference - off}`)
  return (
    <Card class="cc2-live-offset">
      <CardHead icon="z" title="common.live_z_offset" end={<Tag tone="warning">{t('common.session_only')}</Tag>} />
      <small class="text-muted">{t('control.protected_session_adjustment')}</small>
      <div class="my-2 text-3xl">
        {off === null ? '—' : (off > 0 ? '+' : '') + off.toFixed(2)} <small class="text-sm text-muted">mm</small>
      </div>
      <div class="flex gap-2">
        {[-0.05, -0.01, 0.01, 0.05].map(dv => (
          <Button
            key={dv}
            class="flex-1 text-xs"
            disabled={busy || pending || off === null || reference === null}
            onClick={() => adjust(dv)}
          >
            {dv < 0 ? '−' : '+'} {Math.abs(dv).toFixed(2)}
          </Button>
        ))}
      </div>
      <Button
        wide
        class="mt-2"
        disabled={busy || pending || off === null || reference === null || Math.abs(off - reference) < 0.0001}
        onClick={undo}
      >
        {t('control.undo_session_offset')}
      </Button>
      <Warn>{t('control.live_session_adjustment_it_resets')}</Warn>
      {timedOut && <Notice>{t('control.z_offset_readback_timeout')}</Notice>}
    </Card>
  )
}

const Profiles = () => {
  const list = presets.use().list
  const [idx, setIdx] = useState(0),
    [name, setName] = useState(''),
    [nozzle, setNozzle] = useState(''),
    [bed, setBed] = useState('')
  const load = (i: number) => {
    const p = list[i]
    if (p) {
      setIdx(i)
      setName(p.name)
      setNozzle(String(p.nozzle))
      setBed(String(p.bed))
    }
  }
  useEffect(() => load(Math.min(idx, list.length - 1)), [list])
  const save = async () => {
    const n = name.trim().toUpperCase(),
      nz = Number(nozzle),
      b = Number(bed)
    if (
      !nozzle.trim() ||
      !bed.trim() ||
      !Number.isFinite(nz) ||
      !Number.isFinite(b) ||
      !/^[A-Z0-9+_-](?:[A-Z0-9 +_-]{0,14}[A-Z0-9+_-])?$/.test(n) ||
      nz < 0 ||
      nz > NOZZLE_TARGET_MAX ||
      b < 0 ||
      b > 120
    )
      return notify(t('control.invalid_material_profile_values'), 'error')
    const at = list.findIndex(p => p.name.toUpperCase() === n),
      prev = at >= 0 ? list[at] : null
    const item = {
      name: n,
      nozzle: Math.round(nz),
      bed: Math.round(b),
      min: prev?.min || Math.max(120, Math.round(nz - 20)),
      max: prev?.max ? Math.max(prev.max, Math.round(nz)) : Math.min(NOZZLE_TARGET_MAX, Math.round(nz + 20)),
    }
    const next = at >= 0 ? list.map((p, i) => (i === at ? item : p)) : [...list, item]
    try {
      await savePresets(next)
      presets.set({ list: next })
      setIdx(at >= 0 ? at : next.length - 1)
      notify(tpl('control.saved_name_on_the_printer', { name: n }))
    } catch (e) {
      notify(tpl('control.profile_save_failed_error', { error: errText(e) }), 'error')
    }
  }
  const remove = async () => {
    if (list.length <= 1) return notify(t('control.at_least_one_profile_must_remain'), 'error')
    const next = list.filter((_, i) => i !== idx),
      gone = list[idx]
    try {
      await savePresets(next)
      presets.set({ list: next })
      notify(tpl('control.deleted_name', { name: gone.name }))
    } catch (e) {
      notify(tpl('control.profile_deletion_failed_error', { error: errText(e) }), 'error')
    }
  }
  const lab = 'text-xs text-muted'
  return (
    <Card class="cc2-material-presets">
      <CardHead icon="temp" title="control.material_profiles" end={t('control.stored_on_the_printer')} />
      <div class="cc2-profile-fields grid grid-cols-2 items-end gap-2.5 cc2-lg:grid-cols-[1.4fr_1.2fr_1fr_1fr_auto_auto]">
        <label class={lab}>
          {t('control.profile')}
          <Select class="mt-1.5" value={String(idx)} onChange={e => load(+e.currentTarget.value)}>
            {list.map((p, i) => (
              <option key={i} value={i}>
                {p.name} · {p.nozzle}/{p.bed}
              </option>
            ))}
          </Select>
        </label>
        <label class={lab}>
          {t('common.name')}
          <Input class="mt-1.5" maxLength={16} value={name} onInput={e => setName(e.currentTarget.value)} />
        </label>
        <label class={lab}>
          {t('control.nozzle_c')}
          <Input
            class="mt-1.5"
            type="number"
            min="0"
            max={NOZZLE_TARGET_MAX}
            value={nozzle}
            onInput={e => setNozzle(e.currentTarget.value)}
          />
        </label>
        <label class={lab}>
          {t('control.bed_c')}
          <Input
            class="mt-1.5"
            type="number"
            min="0"
            max="120"
            value={bed}
            onInput={e => setBed(e.currentTarget.value)}
          />
        </label>
        <Button variant="primary" onClick={save}>
          {t('control.add_update')}
        </Button>
        <Button variant="danger" onClick={remove}>
          {t('common.delete')}
        </Button>
      </div>
      <p class="mt-2.5 text-muted">{t('control.profiles_are_available_from_every')}</p>
    </Card>
  )
}

export const Control = () => {
  usePoll(refreshPrinter, 1500)
  const link = printer.use()
  const d = link.data
  const v = view(d)
  const shortcut = controlFocus.use()
  useEffect(() => {
    const selector = (
      { fans: '.cc2-fans', tuning: '.cc2-tuning', heating: '[data-bed-drying]' } as Record<string, string>
    )[shortcut.target]
    if (!selector) return
    const card = document.querySelector<HTMLElement>(selector)
    card?.scrollIntoView({ block: 'center' })
    const target = shortcut.target === 'tuning' ? card?.querySelector<HTMLElement>('#tune-pressure-advance') : card
    if (target === card) target?.setAttribute('tabindex', '-1')
    target?.focus({ preventScroll: true })
    controlFocus.set(s => ({ target: '', revision: s.revision }))
  }, [shortcut.target, shortcut.revision])
  const focus = calibrationFocus.use()
  useEffect(() => {
    if (!focus.target) return
    const card = document.querySelector(focus.target === 'shaper' ? '.cc2-shaper' : '.cc2-pid')
    card?.scrollIntoView({ block: 'center' })
    if (focus.target !== 'shaper') {
      const inputs = card?.querySelectorAll<HTMLInputElement>('input')
      inputs?.[focus.target === 'hotend' ? 0 : 1]?.focus({ preventScroll: true })
    }
  }, [focus.target, focus.revision])
  const tag = (s: string) => (
    <Tag tone="warning">
      <Pip /> {s}
    </Tag>
  )
  return (
    <Page
      title="common.control"
      sub="control.movement_temperatures_and_machine"
      tags={
        <>
          {tag(d ? stateText(v) : t('common.connecting'))}
          {tag(v.homed ? `${v.homed.toUpperCase()} ${t('common.homed')}` : t('common.not_homed'))}
        </>
      }
    >
      <div class="cc2-control-columns grid gap-3.5 cc2-lg:grid-cols-2 cc2-xl:grid-cols-3">
        <div class="grid content-start gap-3.5 ">
          <Movement d={d} v={v} />
        </div>
        <div class="grid content-start gap-3.5 ">
          <Temperatures d={d} v={v} />
          <Card class="cc2-fans flex flex-col ">
            <CardHead icon="fan" title="common.fans" />
            <div class="cc2-fan-controls flex flex-1 flex-col">
              <div class="grid gap-5">
                {(['part', 'aux', 'box'] as const).map(k => (
                  <div key={k}>
                    <FanSlider
                      label={k === 'part' ? 'common.part_fan' : k === 'aux' ? 'common.aux_fan' : 'control.chamber_fan'}
                      pct={v.fan(k)}
                      disabled={!d?.connected}
                      onCommit={n => control(`fan:${k}:${n}`)}
                    />
                  </div>
                ))}
              </div>
              <section
                class="cc2-camera-fan-management mt-6 border-t border-edge pt-3.5"
                aria-labelledby="cc2-camera-fan-title"
              >
                <h3 id="cc2-camera-fan-title" class="text-base font-semibold">
                  {t('control.chamber_fan_management')}
                </h3>
                <ExhaustGrille />
                <CavityFanFloor />
              </section>
            </div>
          </Card>
        </div>
        <div class="grid content-start gap-3.5 cc2-lg:col-span-2 cc2-lg:grid-cols-2 cc2-xl:col-span-1 cc2-xl:grid-cols-1 ">
          <ZOffset />
          <PrintTuning compact sliders pressureAdvance>
            <CalibrationTools panel="rotation" />
          </PrintTuning>
        </div>
      </div>
      <div class="cc2-control-calibrations mt-3.5 grid items-stretch gap-3.5 cc2-xl:grid-cols-3">
        <Extruder d={d} v={v} link={link} />
        <PidCalibration d={d} />
        <Card class="cc2-machine">
          <CardHead icon="settings" title="control.machine" />
          <div class="grid auto-rows-fr grid-cols-2 gap-2.5">
            <Button
              class="min-h-11 gap-2"
              variant={v.lightOn ? 'active' : 'default'}
              aria-pressed={v.lightOn}
              title={t(
                v.lightOn ? 'control.internal_light_on_press_to_turn' : 'control.internal_light_off_press_to_turn'
              )}
              onClick={async () => {
                if (await control(v.lightOn ? 'light:off' : 'light:on')) setTimeout(refreshPrinter, 250)
              }}
            >
              <Icon n="light" class="text-cyan" />
              <span>
                {t('common.lights')} {t(v.lightOn ? 'control.on' : 'control.off')}
              </span>
            </Button>
            <Button
              class="min-h-11 gap-2"
              disabled={!v.idle}
              onClick={() => control('system:motors_off', t('common.disable_all_motors'))}
            >
              <Icon n="motors" class="text-cyan" />
              {t('common.motors_off')}
            </Button>
            <Button
              class="min-h-11 gap-2"
              disabled={!v.idle && !d?.recovery?.dump}
              onClick={() => control('system:heaters_off', t('common.turn_all_heaters_off'))}
            >
              <Icon n="temp" class="text-cyan" />
              {t('control.heaters_off')}
            </Button>
            <Button
              class="min-h-11 gap-2"
              disabled={!v.idle}
              onClick={() => control('system:fans_off', t('common.turn_all_fans_off'))}
            >
              <Icon n="fan" class="text-cyan" />
              {t('common.fans_off')}
            </Button>
          </div>
          {(d?.experiments?.quiet_motors || v.motorMode === 'quiet') && (
            <div class="mt-3 border-t border-edge pt-3">
              <div class="mb-2">{t('control.motor_mode')}</div>
              <div class="grid grid-cols-2 gap-2.5">
                {(['quiet', 'normal'] as const).map(mode => (
                  <Button
                    key={mode}
                    class="min-h-12"
                    variant={v.motorMode === mode ? 'active' : 'default'}
                    aria-pressed={v.motorMode === mode}
                    disabled={
                      !v.idle || !link.ok || !d?.connected || (mode === 'quiet' && !d?.experiments?.quiet_motors)
                    }
                    onClick={async () => {
                      const ok = await control(
                        `motors:${mode}`,
                        t(mode === 'quiet' ? 'control.motor_mode_quiet_confirm' : 'control.motor_mode_normal_confirm')
                      )
                      if (ok) setTimeout(refreshPrinter, 250)
                    }}
                  >
                    <Icon n="motors" class="text-cyan" />
                    {t(mode === 'quiet' ? 'control.motor_mode_quiet' : 'control.motor_mode_normal')}
                  </Button>
                ))}
              </div>
              <p class="mt-2 text-xs text-muted">{t('control.motor_mode_hint')}</p>
              {v.motorMode === 'quiet' && (v.printing || v.paused) && (
                <Warn>{t('control.motor_mode_print_warning')}</Warn>
              )}
            </div>
          )}
          <Notice icon="lock">
            <span>
              {t('control.protected_actions')}
              <br />
              <small>{t('control.emergency_stop_is_always_available')}</small>
            </span>
          </Notice>
        </Card>
      </div>
      <div class="cc2-control-profiles mt-3.5">
        <Profiles />
      </div>
      <ExternalFilament />
      <BedDrying />
    </Page>
  )
}
