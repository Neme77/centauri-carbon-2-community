import { useEffect, useRef, useState } from 'preact/hooks'
import { Button } from '@/components/ui/button'
import { Card, CardHead } from '@/components/ui/card'
import { Switch } from '@/components/ui/field'
import { errText, notify, post, request } from '@/lib/api'
import { ask } from '@/lib/confirm'
import { adaptiveLeveling, type Key, setAdaptiveLeveling, t, tpl } from '@/lib/i18n'
import { poll } from '@/lib/poll'

// GET/POST /api/cover-sensor: inverts the cover switch and Canvas nozzle-fan-off pins together in
// autosave.cfg (a printed cover without the magnet otherwise raises error 707). Needs a printer restart.
type CoverState = {
  supported: boolean
  editable: boolean
  disabled: boolean
  custom: boolean
  pending_restart: boolean
  pending_conflict: boolean
  pending_value: boolean | null
  restart: string
}

const RESTART_ERRORS: Record<string, Key> = {
  printer_busy: 'settings.cover_sensor_restart_failed',
  launch_failed: 'settings.cover_sensor_restart_failed',
  reboot_failed: 'settings.cover_sensor_restart_failed',
}

const AdaptiveLeveling = () => {
  const on = adaptiveLeveling.use().enabled
  const [busy, setBusy] = useState(false)
  const lock = useRef(false)
  const toggle = async () => {
    if (lock.current) return
    lock.current = true
    setBusy(true)
    try {
      await setAdaptiveLeveling(!on)
    } catch (e) {
      notify(tpl('common.rejected_error', { error: errText(e) }), 'error')
    } finally {
      lock.current = false
      setBusy(false)
    }
  }
  return (
    <div class="my-2 grid items-center gap-2.5 cc2-md:grid-cols-[230px_1fr_auto]" data-adaptive-leveling>
      <b>{t('settings.adaptive_leveling')}</b>
      <span class="text-xs text-muted">{t('settings.adaptive_leveling_hint')}</span>
      <Switch on={on} label={t('settings.adaptive_leveling')} onClick={busy ? undefined : () => void toggle()} />
    </div>
  )
}

const CoverSensor = () => {
  const [state, setState] = useState<CoverState | null>(null)
  const [busy, setBusy] = useState(false)
  const [restarting, setRestarting] = useState(false)
  const saveInFlight = useRef(false)
  const restartInFlight = useRef(false)
  const mutation = useRef(0)
  const show = (next: CoverState) => {
    setState(next)
    const failed = RESTART_ERRORS[next.restart]
    if (failed && !next.pending_conflict) notify(t(failed), 'error')
  }
  useEffect(() => {
    let live = true
    request('/api/cover-sensor')
      .then(next => {
        if (live && next && typeof next.supported === 'boolean') show(next)
      })
      .catch(() => {})
    return () => {
      live = false
    }
  }, [])
  const waiting = Boolean(state?.pending_restart || state?.pending_conflict)
  useEffect(() => {
    if (!waiting) return
    return poll(async () => {
      if (saveInFlight.current || restartInFlight.current) return
      const generation = mutation.current
      const next: CoverState = await request('/api/cover-sensor')
      if (generation === mutation.current && next && typeof next.supported === 'boolean') show(next)
    }, 4000)
  }, [waiting])
  const restart = async () => {
    if (restartInFlight.current) return
    restartInFlight.current = true
    mutation.current++
    setRestarting(true)
    try {
      if (!(await ask(t('settings.cover_sensor_confirm'), true))) return
      await post('/api/cover-sensor/restart', 'RESTART')
      notify(t('canvas.unload_restarting'))
    } catch (e) {
      notify(tpl('common.rejected_error', { error: errText(e) }), 'error')
    } finally {
      restartInFlight.current = false
      setRestarting(false)
    }
  }
  const save = async (disable: boolean) => {
    if (saveInFlight.current || restartInFlight.current) return
    saveInFlight.current = true
    mutation.current++
    setBusy(true)
    try {
      const next: CoverState = await post('/api/cover-sensor', disable ? 'disable' : 'enable')
      show(next)
      if (next.pending_restart) await restart()
    } catch (e) {
      notify(tpl('common.rejected_error', { error: errText(e) }), 'error')
    } finally {
      saveInFlight.current = false
      setBusy(false)
    }
  }
  if (!state?.supported) return null
  const locked = busy || restarting || !state.editable
  return (
    <div class="mt-3 grid gap-2.5 border-t border-edge pt-3 cc2-md:grid-cols-[230px_1fr_auto]" data-cover-sensor>
      <b>{t('settings.cover_sensor')}</b>
      <div class="grid gap-1.5 text-xs text-muted">
        <p>{t('settings.cover_sensor_hint')}</p>
        <p
          role="alert"
          class="rounded-md border border-red/60 bg-red/10 px-2 py-1.5 text-red"
          data-cover-sensor-warning
        >
          {t('settings.cover_sensor_warning')}
        </p>
        {!state.editable && <p class="text-amber">{t('settings.cover_sensor_unavailable')}</p>}
        {state.pending_conflict && (
          <p role="alert" class="text-amber">
            {t('settings.cover_sensor_conflict')}
          </p>
        )}
        {state.pending_restart && (
          <div class="flex flex-wrap items-center gap-2">
            <p role="status" class="text-cyan">
              {t('settings.cover_sensor_pending')}
            </p>
            <Button
              disabled={!state.editable || busy || restarting || state.restart === 'restarting'}
              onClick={() => void restart()}
            >
              {t('canvas.unload_restart')}
            </Button>
          </div>
        )}
      </div>
      <Switch
        on={!state.disabled}
        label={t('settings.cover_sensor')}
        onClick={locked ? undefined : () => void save(!state.disabled)}
      />
    </div>
  )
}

export const PrinterOptions = () => (
  <Card class="mt-3.5" data-printer-options>
    <CardHead icon="settings" title="settings.printer_options" />
    <AdaptiveLeveling />
    <CoverSensor />
  </Card>
)
