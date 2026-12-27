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
import { printer, refreshPrinter, view } from '@/lib/state'
import { store } from '@/lib/store'

const InputShaper = ({ d, v }: { d: any; v: ReturnType<typeof view> }) => {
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
  return (
    <Card class="cc2-shaper">
      <CardHead icon="settings" title="control.shaper_title" />
      <p class="mb-3 text-xs text-muted">{t('control.shaper_help')}</p>
      <Button wide disabled={!can} onClick={start}>
        {t('control.shaper_start')}
      </Button>
      {!idle && <Notice>{t('common.available_when_idle')}</Notice>}
      {idle && !homed && <Notice>{t('control.motion_requires_homing_commands')}</Notice>}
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
  const link = printer.use()
  const d = link.data
  const v = view(d)
  const focus = calibrationFocus.use()
  useEffect(() => {
    if (!focus.target) return
    const card = document.querySelector(focus.target === 'shaper' ? '.cc2-shaper' : '.cc2-pid')
    card?.scrollIntoView({ block: 'center' })
    if (focus.target !== 'shaper') {
      const inputs = card?.querySelectorAll<HTMLInputElement>('input')
      inputs?.[focus.target === 'hotend' ? 0 : 1]?.focus({ preventScroll: true })
    }
    calibrationFocus.set(s => ({ target: '', revision: s.revision }))
  }, [focus.target, focus.revision])
  return (
    <Page title="common.calibrations" sub="calibrations.sub">
      <div class="cc2-calibrations-grid grid items-stretch gap-3.5 cc2-lg:grid-cols-2">
        <InputShaper d={d} v={v} />
        <PidCalibration d={d} />
      </div>
      <div class="cc2-calibrations-native mt-3.5">
        <CalibrationTools />
      </div>
    </Page>
  )
}
