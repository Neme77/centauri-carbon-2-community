import { Tabs } from '@/components/ui/tabs'
import { Icon } from '@/components/icons'
import { Tag, Pip } from '@/components/ui/badge'
import { NozzleExpansion } from './nozzle-expansion'
import { NativePanel } from './bed-plates'
import { useEffect, useRef, useState } from 'preact/hooks'
import { Button } from '@/components/ui/button'
import { Card, CardHead, Page } from '@/components/ui/card'
import { Input } from '@/components/ui/field'
import { Notice } from '@/components/shared'
import { control, errText, notify, post, request } from '@/lib/api'
import { ask } from '@/lib/confirm'
import { t, tpl } from '@/lib/i18n'
import { CalibrationTools } from './calibration-tools'
import { calibrationFocus } from '@/lib/quick'
import { usePoll } from '@/lib/poll'
import { nav, openCalibration, printer, refreshPrinter, view } from '@/lib/state'
import { store } from '@/lib/store'

const shaperState = ({ data: d, ok }: ReturnType<typeof printer.get>) => {
  const v = view(d)
  const fresh =
    ok && d?.connected && Number.isFinite(d.last_message_age) && d.last_message_age >= 0 && d.last_message_age <= 15
  const idle =
    fresh &&
    typeof d.motion?.homed_axes === 'string' &&
    d.machine?.status === 1 &&
    d.machine?.sub_status !== 2503 &&
    !v.printing &&
    !v.paused &&
    !['printing', 'paused'].includes(d.print?.native?.state) &&
    !d.screws_session?.active &&
    !d.bed_drying?.active
  const homed = ['x', 'y', 'z'].every(axis => v.homed.includes(axis))
  return { fresh, idle, homed, axes: v.homed }
}

const InputShaper = () => {
  const link = printer.use()
  const { fresh, idle, homed, axes } = shaperState(link)
  const [status, setStatus] = useState<any>(null)
  const [sending, setSending] = useState(false)
  const [homeAt, setHomeAt] = useState(0)
  const lock = useRef(false)
  const read = useRef(0)
  const refresh = async () => {
    const id = ++read.current
    const next = await request('/api/console').catch(() => null)
    if (id !== read.current) return
    setStatus(next)
    return next
  }
  usePoll(() => (lock.current ? undefined : refresh()), 3000)
  // An accepted home is not a position report. Wait for a poll sent after it.
  const ready = idle && link.at > homeAt && status?.busy === false && !sending
  const run = async (action: 'home' | 'calibrate', button: HTMLButtonElement) => {
    const home = action === 'home'
    if (!ready || (home ? homed : !homed) || lock.current) return
    lock.current = true
    setSending(true)
    try {
      if (!(await ask(t(home ? 'common.home_all_axes' : 'control.shaper_confirm'))) || !button.isConnected) return
      // Check again after confirmation. Never substitute one action for the other.
      const [current] = await Promise.all([refresh(), refreshPrinter()])
      if (!button.isConnected) return
      const now = shaperState(printer.get())
      if (!now.idle || (home ? now.homed : !now.homed) || current?.busy !== false) {
        notify(t('control.motion_refreshing'), 'error')
        return
      }
      if (home) {
        if (await control('home:ALL')) {
          setHomeAt(performance.now())
          await refresh()
        }
        return
      }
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
  return (
    <Card class="cc2-shaper flex flex-col">
      <CardHead
        icon="settings"
        title="control.shaper_title"
        end={
          <Button
            data-shaper-home
            class="min-h-8 gap-1.5 px-2 py-1 text-xs text-cyan"
            title={t('common.home_all')}
            aria-label={t('common.home_all')}
            disabled={!ready || homed}
            onClick={e => run('home', e.currentTarget)}
          >
            <Icon n="home" class="size-4" />
            <span class="hidden cc2-sm:inline">{t('common.home_all')}</span>
          </Button>
        }
      />
      <div class="mb-3 flex flex-wrap items-center justify-between gap-2 rounded-md border border-edge bg-field/60 px-3 py-2">
        <span class="text-xs text-muted">{t('control.homed_status')}</span>
        <div class="flex gap-2">
          {['x', 'y', 'z'].map(axis => {
            const known = fresh && axes.includes(axis)
            return (
              <Tag key={axis} tone={known ? 'ok' : 'default'}>
                <Pip hollow={!known} />
                {axis.toUpperCase()}
                <span class="sr-only">{t(known ? 'common.homed' : 'common.not_homed')}</span>
              </Tag>
            )
          })}
        </div>
      </div>
      <p class="mb-3 text-xs text-muted">{t('control.shaper_help')}</p>
      <Button
        data-shaper-start
        wide
        class="mt-auto"
        disabled={!ready || !homed}
        onClick={e => run('calibrate', e.currentTarget)}
      >
        {t('control.shaper_start')}
      </Button>
      {fresh && link.data.machine?.status === 10 ? (
        <Notice>{t('state.manual_homing')}</Notice>
      ) : (
        !idle && <Notice>{t('common.available_when_idle')}</Notice>
      )}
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
    </Card>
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

export const Calibrations = () => {
  usePoll(refreshPrinter, 1500)
  const d = printer.use().data
  const { calibration: section } = nav.use()
  const { revision } = calibrationFocus.use()
  const tools = section === 'tools' || section === 'cell'
  useEffect(() => {
    const { target } = calibrationFocus.get()
    if (!tools || (!target && section !== 'cell')) return
    const selector = section === 'cell' ? '.cc2-cell-tools' : target === 'shaper' ? '.cc2-shaper' : '.cc2-pid'
    const card = document.querySelector<HTMLElement>(selector)
    if (target) calibrationFocus.set({ target: '' })
    card?.scrollIntoView({ block: 'nearest' })
    if (!card || selector !== '.cc2-pid') return
    const field = card.querySelectorAll<HTMLInputElement>('input')[target === 'hotend' ? 0 : 1]
    if (!field) return
    // PID inputs can start disabled while telemetry arrives. Never steal the user's focus later.
    const stop = () => {
      observer.disconnect()
      window.clearTimeout(timer)
      document.removeEventListener('pointerdown', stop, true)
      document.removeEventListener('keydown', stop, true)
    }
    const focus = () => {
      if (field.disabled) return
      stop()
      if (field.isConnected && (document.activeElement === document.body || document.activeElement?.tagName === 'MAIN'))
        field.focus({ preventScroll: true })
    }
    const observer = new MutationObserver(focus)
    const timer = window.setTimeout(stop, 3000)
    document.addEventListener('pointerdown', stop, true)
    document.addEventListener('keydown', stop, true)
    observer.observe(field, { attributes: true, attributeFilter: ['disabled'] })
    focus()
    return stop
  }, [revision, section, tools])
  return (
    <Page title="common.calibrations" sub="calibrations.sub">
      <div class="cc2-calibration-tabs">
        <Tabs
          items={[
            { id: 'tools', label: t('calibrations.tools'), icon: <Icon n="control" /> },
            { id: 'nozzle', label: t('nozzle.tab'), icon: <Icon n="temp" /> },
            { id: 'advanced', label: t('appearance.advanced'), icon: <Icon n="lock" /> },
          ]}
          value={tools ? 'tools' : section}
          onChange={openCalibration}
        />
      </div>
      {section === 'nozzle' ? (
        <NozzleExpansion />
      ) : section === 'advanced' ? (
        <NativePanel />
      ) : (
        <>
          <div class="cc2-calibrations-grid grid items-stretch gap-3.5 cc2-lg:grid-cols-2">
            <InputShaper />
            <PidCalibration d={d} />
          </div>
          <div class="cc2-calibrations-native mt-3.5">
            <CalibrationTools />
          </div>
        </>
      )}
    </Page>
  )
}
