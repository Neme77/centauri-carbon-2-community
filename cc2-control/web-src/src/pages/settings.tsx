import { useEffect, useLayoutEffect, useRef, useState } from 'preact/hooks'
import { ask } from '@/lib/confirm'
import { cn } from '@/lib/utils'
import { Card, CardHead, Page } from '@/components/ui/card'
import { Button } from '@/components/ui/button'
import { Tag } from '@/components/ui/badge'
import { Input, PasswordInput, Select, Switch } from '@/components/ui/field'
import { Tabs } from '@/components/ui/tabs'
import { GithubIcon } from '@/components/github-icon'
import { FirmwareVersionRows } from '@/components/firmware-versions'
import { Activity, Info, Link, Palette, Plug, RefreshCw, Undo2, Archive, FileDown } from 'lucide-preact'
import { errText, notify, post, request } from '@/lib/api'
import { collectDiagnostics } from '@/lib/diagnostics'
import {
  setPersistentCamera,
  PRINTER_NAME_DEFAULT,
  printerName,
  preferencesRecovery,
  printerNameValid,
  savePrinterName,
  detectLanguage,
  i18n,
  type Key,
  LANGUAGE_OPTIONS,
  setLanguage,
  setTheme,
  t,
  THEME_CHOICES,
  theme,
  tpl,
} from '@/lib/i18n'
import { appearance, selectTheme } from '@/lib/appearance'
import { QUICK_DEFAULTS, saveQuickActions } from '@/lib/quick'
import { ls } from '@/lib/store'
import { spools, refreshSpools, refusalText, saveSpoolmanConfig } from '@/lib/spools'
import { usePoll } from '@/lib/poll'
import { refreshRfidLifecycle, rfidHostRecord, rfidLifecycle } from '@/lib/rfid-lifecycle'
import {
  pandabreath,
  pandabreathDefaultHost,
  pandabreathHost,
  pandabreathName,
  setPandaBreathEnabled,
  setPandaBreathFirmware,
  setPandaBreathHost,
} from '@/lib/pandabreath'
import {
  cameraUrlSetting,
  health,
  nav,
  openAppearance,
  openSettings,
  type SettingsTab,
  refreshHealth,
  refreshSetup,
} from '@/lib/state'
import { TrustedHosts } from '@/components/trusted-hosts'
import { RememberLan } from '@/components/remember-lan'
import { HomeAssistant } from '@/components/home-assistant'
import { experimental, refreshExperiments, type ExperimentState } from '@/lib/experiments'
import { forgetLanCode, rememberedLan, lanRequest, useLanCode } from '@/lib/lan-code'
import { Updates } from './Updates'
import { Backup } from './Backup'
import { Experiments } from './Experiments'
import { AutoLight } from '@/components/auto-light'
import { PrinterOptions } from '@/components/printer-options'
import { Network } from './Network'
import { ElegooSlicerGuide } from './elegooslicer-guide'

const TABS = [
  [Link, 'network.connections'],
  [Plug, 'settings.integrations'],
  [Palette, 'settings.appearance'],
  [Info, 'settings.about'],
  [RefreshCw, 'updates.title'],
  [Archive, 'backup.title'],
] as const
const TAB_ROUTES: SettingsTab[] = ['connection', 'integrations', 'appearance', 'about', 'updates', 'backup']
const G = { size: 16, strokeWidth: 1 }
const Dot = () => <i class="inline-block size-2 rounded-full bg-current align-middle" />
const Field = ({ label, help, htmlFor, children }: { label: Key; help?: Key; htmlFor?: string; children: any }) => (
  <div class="my-2.5 grid items-center gap-x-3.5 gap-y-1 cc2-md:grid-cols-[170px_minmax(220px,480px)]">
    {htmlFor ? (
      <label htmlFor={htmlFor} class="font-semibold">
        {t(label)}
      </label>
    ) : (
      <span class="font-semibold">{t(label)}</span>
    )}
    {children}
    {help && <span class="text-xs text-muted cc2-md:col-start-2">{t(help)}</span>}
  </div>
)
const Kv = ({ k, text, v }: { k?: Key; text?: string; v: any }) => (
  <>
    <span>{text ?? (k && t(k))}</span>
    <b>{v}</b>
  </>
)

const Connection = () => {
  const restartTimer = useRef(0)
  useEffect(() => () => clearTimeout(restartTimer.current), [])
  const { data: h, setup } = health.use()
  const [code, setCode] = useState(''),
    [busy, setBusy] = useState(false)
  const mqtt = Boolean(h?.mqtt_connected && h?.mqtt_registered),
    ready = Boolean(setup?.configured && mqtt && setup?.snapshot_received)
  const verify = async () => {
    const v = code.trim()
    if (!v) return notify(t('settings.enter_the_new_lan_access_code'), 'error')
    try {
      const s = await request('/api/setup'),
        re = Boolean(s.configured)
      if (re && !(await ask(t('settings.replace_the_saved_lan_code_only')))) return
      await post(re ? '/api/setup/revalidate' : '/api/setup', v)
      forgetLanCode()
      setCode('')
      setBusy(true)
      notify(t('settings.lan_access_code_saved_restarting'))
      restartTimer.current = window.setTimeout(() => location.reload(), 30000)
    } catch (e) {
      setBusy(false)
      notify(tpl('settings.verification_failed_error', { error: errText(e) }), 'error')
    }
  }
  const test = async () => {
    try {
      await Promise.all([request('/api/health'), request('/api/printer'), request('/api/setup')])
      notify(t('settings.cc2_and_mqtt_connection_are'))
    } catch (e) {
      notify(tpl('settings.connection_test_failed_error', { error: errText(e) }), 'error')
    }
  }
  return (
    <Card>
      <CardHead icon="link" title="network.cc2_access" sub="settings.network_and_device_access_settings" />
      <Field label="settings.printer_ip" help="settings.current_ip_address_read_only" htmlFor="printer-ip">
        <Input id="printer-ip" value={location.hostname} readOnly />
      </Field>
      <Field label="settings.lan_access_code" help="settings.first_launch_requires_the_printer" htmlFor="lan-code">
        <div class="cc2-lan-code-row flex min-w-0 items-center gap-2">
          <PasswordInput
            id="lan-code"
            class="min-w-0 flex-1"
            value={code}
            onInput={e => setCode(e.currentTarget.value)}
          />
          <Button class="shrink-0 whitespace-nowrap px-3" disabled={busy} onClick={verify}>
            {t(setup?.configured ? 'settings.change_revalidate' : 'settings.verify')}
          </Button>
        </div>
        <span class={cn('text-xs cc2-md:col-start-2', ready ? 'text-green' : 'text-amber')}>
          <Dot />{' '}
          {busy
            ? t('settings.restarting')
            : t(
                !setup
                  ? 'common.checking_configuration'
                  : ready
                    ? 'settings.configured'
                    : setup.configured
                      ? 'settings.revalidation_required'
                      : 'settings.configuration_required'
              )}
        </span>
      </Field>
      <RememberLan />
      <Field label="settings.mqtt_connection">
        <div class="flex flex-wrap items-center gap-3">
          <Tag tone={mqtt ? 'ok' : 'warning'}>
            <Dot /> {t(mqtt ? 'common.connected' : 'settings.waiting')}
          </Tag>
          <Button onClick={test}>
            <RefreshCw {...G} />
            {t('settings.reconnect_test')}
          </Button>
        </div>
      </Field>
    </Card>
  )
}

const SpoolmanIntegration = () => {
  const { data, ok } = spools.use()
  const [busy, setBusy] = useState(false)
  const changing = useRef(false)
  usePoll(refreshSpools, 20000)
  const toggle = async () => {
    if (changing.current || !ok || !data?.available) return
    changing.current = true
    setBusy(true)
    try {
      await saveSpoolmanConfig({ enabled: !data.spoolman_enabled })
      await refreshSpools()
    } catch (error) {
      notify(refusalText(error), 'error')
    } finally {
      changing.current = false
      setBusy(false)
    }
  }
  return (
    <div class="my-2 grid items-center gap-2.5 cc2-md:grid-cols-[230px_1fr_auto]" aria-busy={busy}>
      <b>{t('settings.spoolman_enable')}</b>
      <span class="text-muted">{t('settings.spoolman_hint')}</span>
      {ok && data?.available ? (
        <Switch
          on={data.spoolman_enabled === true}
          label={t('settings.spoolman_enable')}
          onClick={busy ? undefined : toggle}
        />
      ) : (
        <span class="text-xs text-muted">{t('spools.loading')}</span>
      )}
    </div>
  )
}

type BreathBinding = { breath_display: string; breath_supported: boolean }
const BreathDisplay = ({ link, update }: { link: BreathBinding | null; update: (v: BreathBinding) => void }) => {
  const { data, ok } = experimental.use()
  const db = pandabreath.use()
  const [code, setCode, clearCode] = useLanCode()
  const remembered = rememberedLan.use().code
  const [token, setToken] = useState('')
  const [busy, setBusy] = useState(false)
  const lock = useRef(false)
  const binding = link?.breath_display
  const active = !!binding && binding !== 'off' && binding !== 'invalid'
  const host = pandabreathHost(db)
  useLayoutEffect(() => setToken(''), [host, db.enabled, db.dragonbreath, binding])
  if (!data || !link || !binding || (!active && (!db.enabled || !link.breath_supported))) return null
  const validIp =
    /^(10\.|192\.168\.|172\.(1[6-9]|2[0-9]|3[01])\.)/.test(host) &&
    host.split('.').length === 4 &&
    host.split('.').every(p => /^(0|[1-9]\d?\d?)$/.test(p) && +p <= 255) &&
    !/\.(0|255)$/.test(host)
  const allowed =
    ok &&
    data.ready &&
    binding !== 'invalid' &&
    !!code.trim() &&
    !busy &&
    (active || (data.native_popups && validIp && /^[!-~]{0,64}$/.test(token)))
  const toggle = async () => {
    if (!allowed || lock.current) return
    lock.current = true
    setBusy(true)
    const type = db.dragonbreath ? 'D' : 'P'
    const config = active ? 'off' : `${type}:${host}:${db.dragonbreath ? token : ''}`
    try {
      const updated: BreathBinding = await lanRequest('/api/experiments', code, {
        body: `breath:${binding}:${config}`,
      })
      if (updated.breath_display !== (active ? 'off' : `${type}@${host}`))
        throw new Error(t('settings.display_popups_unavailable'))
      update(updated)
      clearCode()
      notify(t('experiments.saved'))
    } catch (error) {
      notify(errText(error), 'error')
      await request('/api/breath-binding')
        .then(update)
        .catch(() => {})
    } finally {
      setToken('')
      setBusy(false)
      lock.current = false
    }
  }
  return (
    <div data-breath-display class="my-3 grid items-center gap-2.5 cc2-md:grid-cols-[230px_1fr_auto]" aria-busy={busy}>
      <b>{t('settings.breath_screen')}</b>
      <div class="grid gap-2 text-muted">
        {active && (
          <strong>
            {t(binding.startsWith('D') ? 'common.dragonbreath' : 'common.pandabreath')} · {binding.slice(2)}
          </strong>
        )}
        <p>{t('settings.breath_hint')}</p>
        {!data.native_popups && <small>{t('settings.display_popups')}</small>}
        {!active && !validIp && <small class="text-amber">{t('settings.breath_ip')}</small>}
        {!active && db.dragonbreath && (
          <label htmlFor="dragon-key">
            {t('settings.breath_token')}
            <PasswordInput
              id="dragon-key"
              value={token}
              autoComplete="off"
              disabled={busy}
              onInput={e => setToken(e.currentTarget.value)}
            />
          </label>
        )}
        {!ok || !data.ready || binding === 'invalid' ? (
          <small>{t('settings.display_popups_unavailable')}</small>
        ) : (
          !remembered && (
            <label htmlFor="breath-lan">
              {t('settings.lan_access_code')}
              <PasswordInput
                id="breath-lan"
                value={code}
                disabled={busy}
                autoComplete="off"
                onInput={e => setCode(e.currentTarget.value)}
              />
            </label>
          )
        )}
      </div>
      <fieldset disabled={!allowed} class="min-w-0 disabled:opacity-50">
        <Switch on={active} label={t('settings.breath_screen')} onClick={toggle} />
      </fieldset>
    </div>
  )
}

const NativePopupsIntegration = () => {
  const { data, ok } = experimental.use()
  const [code, setCode, clearCode] = useLanCode()
  const remembered = rememberedLan.use().code
  const [busy, setBusy] = useState(false)
  const changing = useRef(false)
  if (typeof data?.native_popups_supported !== 'boolean') return null
  const supported = data.native_popups_supported
  const allowed = ok && supported && data.ready && data.native_popups_editable && !!code.trim()
  const toggle = async () => {
    if (!allowed || changing.current) return
    changing.current = true
    setBusy(true)
    try {
      const updated: ExperimentState = await lanRequest('/api/experiments', code, {
        body: data.native_popups ? 'native-popups:off' : 'native-popups:on',
      })
      if (!updated.native_popups_supported || updated.native_popups !== !data.native_popups)
        throw new Error(t('settings.display_popups_unavailable'))
      experimental.set({ data: updated, ok: true })
      clearCode()
      notify(t('experiments.saved'))
    } catch (error) {
      notify(errText(error), 'error')
      await refreshExperiments()
    } finally {
      changing.current = false
      setBusy(false)
    }
  }
  return (
    <div class="my-3 grid items-center gap-2.5 cc2-md:grid-cols-[230px_1fr_auto]" aria-busy={busy}>
      <b>{t('settings.display_popups')}</b>
      <div class="min-w-0">
        <p class="text-muted">{t('settings.display_popups_hint')}</p>
        {ok && !supported ? (
          <small class="block text-amber" role="status">
            {t('settings.display_popups_unrecognized')}
          </small>
        ) : !ok || !data.native_popups_editable || !data.ready ? (
          <small class="text-muted">{t('settings.display_popups_unavailable')}</small>
        ) : !remembered ? (
          <label class="mt-2 block max-w-xs" htmlFor="popup-lan">
            {t('settings.lan_access_code')}
            <PasswordInput
              class="mt-1"
              id="popup-lan"
              value={code}
              disabled={busy}
              onInput={e => setCode(e.currentTarget.value)}
              autoComplete="off"
            />
          </label>
        ) : null}
      </div>
      <fieldset disabled={busy || !allowed} class="min-w-0 disabled:opacity-50">
        <Switch on={data.native_popups === true} label={t('settings.display_popups')} onClick={toggle} />
      </fieldset>
    </div>
  )
}

// The server offers only a reversible host-side repair. No action here
// may dispatch activation, restore, live tag capture or a reboot.
const RfidReconcile = () => {
  const { data } = rfidLifecycle.use()
  const [busy, setBusy] = useState(false)
  const [message, setMessage] = useState<Parameters<typeof t>[0] | ''>('')
  const [reason, setReason] = useState('')
  const mounted = useRef(true)
  const lock = useRef(false)
  useEffect(() => {
    mounted.current = true
    return () => {
      mounted.current = false
    }
  }, [])
  const here = () => {
    const current = rfidLifecycle.get().data
    return (
      mounted.current &&
      location.hash === '#settings/integrations' &&
      current?.recovery_required === true &&
      current.reconcile_available === true &&
      !current.reconcile_pending &&
      !current.busy &&
      !current.reboot_required
    )
  }
  const check = async () => {
    if (lock.current || !here()) return
    lock.current = true
    setBusy(true)
    setMessage('')
    setReason('')
    let applied = false
    try {
      const offer = await post('/api/rfid/lifecycle/action', 'reconcile-check')
      let status = offer?.status
      const removing = status === 'removal_ready'
      if (status === 'ready' || removing) {
        if (!here() || typeof offer.token !== 'string' || !/^[0-9a-f]{32}$/.test(offer.token)) {
          setMessage('rfid.reconcile_hold')
          return
        }
        const prompt = removing ? t('rfid.reconcile_removal_confirm') : t('rfid.reconcile_confirm')
        const label = removing ? t('rfid.reconcile_archive') : t('rfid.reconcile')
        if (!(await ask(prompt, true, undefined, label))) return
        if (!here()) return
        applied = true
        const command = removing ? 'reconcile-archive:' : 'reconcile-apply:'
        const result = await post('/api/rfid/lifecycle/action', command + offer.token)
        status = result?.status
      }
      if (!mounted.current) return
      if (status === 'reboot') setMessage('rfid.reconcile_reboot')
      else if (status === 'busy' || status === 'changed') setMessage('rfid.reconcile_busy')
      else if (status === 'interrupted') setMessage('rfid.reconcile_interrupted')
      else if (status === 'backup') setMessage('rfid.reconcile_backup')
      else if (applied && status === 'uncertain') setMessage('rfid.reconcile_uncertain')
      else if (['history', 'pending', 'profile', 'collision', 'unresolved', 'unsupported'].includes(status)) {
        setMessage('rfid.reconcile_hold')
        setReason(status.toUpperCase())
      } else setMessage(applied ? 'rfid.reconcile_uncertain' : 'rfid.reconcile_hold')
    } catch (e) {
      if (mounted.current) {
        setMessage(applied ? 'rfid.reconcile_uncertain' : 'rfid.reconcile_hold')
        notify(errText(e), 'error')
      }
    } finally {
      if (mounted.current) {
        await refreshRfidLifecycle()
        if (mounted.current) setBusy(false)
      }
      lock.current = false
    }
  }
  const pending = data?.reconcile_pending || message === 'rfid.reconcile_reboot'
  return (
    <div data-rfid-reconciliation class="grid justify-items-start gap-3">
      <p role="status" data-rfid-lifecycle class="text-sm text-muted">
        {t(pending ? 'rfid.reconcile_reboot' : message || 'rfid.reconcile_hint')}
        {!pending && reason && <span class="block">{tpl('rfid.reconcile_code', { code: reason })}</span>}
      </p>
      {!pending && message !== 'rfid.reconcile_uncertain' && (
        <Button data-rfid-reconcile disabled={busy || data?.busy || data?.reboot_required} onClick={() => void check()}>
          {t('rfid.reconcile')}
        </Button>
      )}
    </div>
  )
}

const CanvasFirmware = () => {
  const { data } = rfidLifecycle.use()
  const [busy, setBusy] = useState(false)
  const lock = useRef(false)
  const mounted = useRef(true)
  useEffect(() => {
    mounted.current = true
    return () => {
      mounted.current = false
    }
  }, [])
  if (!data?.installed) return null
  const review = data.recovery_required || data.rfid_isolated || data.reconcile_pending
  const reconcile = data.reconcile_available === true && data.recovery_required === true
  const available = data.metadata_valid && !review && !data.reboot_required
  const action =
    available &&
    (data.phase === 5
      ? 'restore'
      : data.phase === 8
        ? 'remove'
        : data.phase === -1 || data.phase === 10
          ? 'activate'
          : (data.retry_required || data.result === 1) && [1, 2, 4, 7, 9].includes(data.phase)
            ? 'resume'
            : null)
  const hostRecord = rfidHostRecord(data)
  const continueValidation = action === 'resume' && [1, 2].includes(data.phase) && data.result !== 1
  const message = review
    ? 'rfid.lifecycle_recovery'
    : busy || data.busy
      ? 'rfid.lifecycle_working'
      : data.reboot_required
        ? null
        : continueValidation
          ? 'rfid.lifecycle_validation_ready'
          : data.result === 1 || data.retry_required
            ? 'rfid.lifecycle_action_failed'
            : data.phase === 8
              ? 'rfid.lifecycle_stock'
              : data.phase === -1 || data.phase === 10
                ? 'rfid.lifecycle_dormant'
                : action
                  ? null
                  : 'rfid.lifecycle_waiting'

  const label =
    action === 'restore'
      ? 'rfid.lifecycle_restore'
      : action === 'remove'
        ? 'rfid.lifecycle_remove'
        : action === 'resume'
          ? continueValidation
            ? 'rfid.lifecycle_continue_validation'
            : 'rfid.lifecycle_resume'
          : 'rfid.install_canvas_firmware'
  const run = async () => {
    if (!action || lock.current || data.busy || data.recovery_required || data.reboot_required) return
    lock.current = true
    setBusy(true)
    try {
      const confirmation =
        action === 'restore'
          ? 'rfid.lifecycle_restore_confirm'
          : action === 'remove'
            ? 'rfid.lifecycle_remove_confirm'
            : action === 'activate'
              ? 'rfid.lifecycle_activate_confirm'
              : continueValidation
                ? 'rfid.lifecycle_validation_confirm'
                : 'rfid.lifecycle_confirm'
      // Activation blocks printer changes until it completes and cannot be cancelled: warn, and focus Cancel.
      if (action === 'restore') {
        if (!hostRecord) return
        const warning = [t('rfid.rewrite_warning'), t(confirmation)].join('\n\n')
        if (!(await ask(warning, true, undefined, t(label)))) return
        // Never submit an old confirmation after navigation or a change of state.
        const current = await request('/api/rfid/lifecycle')
        if (
          rfidHostRecord(current) !== hostRecord ||
          rfidHostRecord(rfidLifecycle.get().data) !== hostRecord ||
          !mounted.current ||
          location.hash !== '#settings/integrations'
        ) {
          notify(t('rfid.check_unknown'), 'error')
          await refreshRfidLifecycle()
          return
        }
      } else if (!(await ask(t(confirmation), action === 'activate'))) return
      await post('/api/rfid/lifecycle/action', action)
      await refreshRfidLifecycle()
    } catch (e) {
      notify(errText(e), 'error')
    } finally {
      lock.current = false
      setBusy(false)
    }
  }
  return (
    <Card data-canvas-firmware>
      <CardHead icon="settings" title="rfid.canvas_firmware" />
      {!reconcile && message && (
        <p role="status" data-rfid-lifecycle class="mb-2 text-sm text-muted">
          {t(message)}
        </p>
      )}
      {reconcile ? (
        <RfidReconcile />
      ) : action === 'restore' ? (
        <div class="grid justify-items-start gap-3" data-rfid-host>
          <p role="status" class="text-sm text-muted">
            {t('rfid.host_only')}
          </p>
          <Button
            data-rfid-check
            disabled={busy || !hostRecord}
            onClick={() => {
              location.hash = '#canvas/rfid'
            }}
          >
            {t('rfid.check_read')}
          </Button>
          <details key={hostRecord || 'unavailable'} class="w-full border-t border-edge pt-2" data-rfid-advanced>
            <summary class="cursor-pointer text-sm text-muted">{t('rfid.firmware_options')}</summary>
            <p class="my-2 text-sm text-amber">{t('rfid.rewrite_warning')}</p>
            <Button data-rfid-restore variant="danger" disabled={busy || !hostRecord} onClick={() => void run()}>
              {t(label)}
            </Button>
          </details>
        </div>
      ) : action ? (
        <Button disabled={busy || data.busy} onClick={() => void run()}>
          {t(label)}
        </Button>
      ) : null}
    </Card>
  )
}

const Integrations = () => {
  const checking = useRef(false)
  const [orcaBusy, setOrcaBusy] = useState(false)
  // Test the actual Moonraker and Canvas sync endpoints, not only the app version.
  const testOrca = async () => {
    if (checking.current) return
    checking.current = true
    setOrcaBusy(true)
    try {
      const info = await request('/server/info')
      if (info?.result?.klippy_connected !== true) {
        notify(t('settings.orca_sync_disconnected'), 'error')
        return
      }
      const lanes = await request('/server/database/item?namespace=lane_data')
      const value = lanes?.result?.value
      if (lanes?.result?.namespace !== 'lane_data' || !value || typeof value !== 'object' || Array.isArray(value))
        throw Error(t('settings.orca_sync_pending'))
      const count = Object.entries(value).filter(([key, row]) => {
        if (!/^lane[1-4]$/.test(key) || !row || typeof row !== 'object' || Array.isArray(row)) return false
        const entry = row as Record<string, unknown>
        return (
          entry.lane === String(Number(key.slice(4)) - 1) &&
          typeof entry.material === 'string' &&
          entry.material.trim().length > 0 &&
          typeof entry.color === 'string' &&
          /^(?:#|0x)?[0-9a-f]{6}(?:[0-9a-f]{2})?$/i.test(entry.color)
        )
      }).length
      if (count) notify(tpl('settings.orca_sync_ready', { count }))
      else notify(t('settings.orca_sync_pending'))
    } catch (error) {
      notify(tpl('settings.orca_compatibility_unavailable', { error: errText(error) }), 'error')
    } finally {
      checking.current = false
      setOrcaBusy(false)
    }
  }
  const ping = async (url: string, ok: Key, fail: Key, parse?: (r: any) => string) => {
    try {
      const r = await fetch(url)
      if (!r.ok) throw Error(String(r.status))
      const m = parse ? tpl(ok, { text: parse(await r.json()) }) : t(ok)
      notify(m)
    } catch (e) {
      notify(tpl(fail, { error: errText(e) }), 'error')
    }
  }
  const row = 'my-2 grid items-center gap-2.5 cc2-md:grid-cols-[230px_1fr_auto]'
  const db = pandabreath.use()
  const dbName = { name: t(pandabreathName(db)) }
  const dbDefault = pandabreathDefaultHost(db.dragonbreath)
  const [link, setLink] = useState<BreathBinding | null>(null)
  useEffect(() => {
    let active = true
    request('/api/breath-binding')
      .then(v => {
        if (active) setLink(v)
      })
      .catch(() => {})
    return () => {
      active = false
    }
  }, [])
  const binding = link?.breath_display
  const bound = !!binding && binding !== 'off' && binding !== 'invalid'
  const unbindFirst = () => {
    if (bound) notify(t('settings.breath_unlink'), 'error')
    return bound
  }
  const savedDbHost = pandabreathHost(db)
  const [dbHost, setDbHost] = useState(savedDbHost)
  useEffect(() => setDbHost(savedDbHost), [savedDbHost]) // the firmware switch changes the default address
  const saveDbHost = () => {
    if (unbindFirst()) return
    if (setPandaBreathHost(dbHost)) notify(tpl('settings.pandabreath_address_saved', dbName))
    else notify(tpl('settings.pandabreath_address_invalid', { host: dbDefault }), 'error')
  }
  return (
    <Card>
      <CanvasFirmware />
      <CardHead icon="plug" title="settings.integrations" sub="settings.service_configuration_for_local" />
      <SpoolmanIntegration />
      <HomeAssistant />
      <NativePopupsIntegration />
      <div class={row}>
        <b>{t('settings.panda_breath_compatibility')}</b>
        <span class="text-muted">{t('settings.read_only_compatibility_endpoint')}</span>
        <Button
          onClick={() =>
            ping(
              `http://${location.hostname}:7125/server/info`,
              'settings.panda_endpoint_available',
              'settings.panda_endpoint_unavailable_error'
            )
          }
        >
          <Activity {...G} />
          {t('settings.test_endpoint')}
        </Button>
      </div>
      <div class={row}>
        <b>{t('settings.orcaslicer_compatibility')}</b>
        <span class="text-muted">{t('settings.octo_klipper_test_endpoint')}</span>
        <Button disabled={orcaBusy} onClick={testOrca}>
          <Activity {...G} />
          {t('settings.test_orca')}
        </Button>
      </div>
      <ElegooSlicerGuide row={row} />
      <div class={row}>
        <b>{tpl('settings.pandabreath_page', dbName)}</b>
        <span class="text-muted">{tpl('settings.pandabreath_page_description', dbName)}</span>
        <Switch
          on={db.enabled}
          label={tpl('settings.pandabreath_page', dbName)}
          onClick={() => {
            if (!db.enabled || !unbindFirst()) setPandaBreathEnabled(!db.enabled)
          }}
        />
      </div>
      {db.enabled && (
        <div class={row}>
          <b>{t('settings.pandabreath_dragonbreath')}</b>
          <span class="text-muted">{t('settings.pandabreath_dragonbreath_description')}</span>
          <Switch
            on={db.dragonbreath}
            label={t('settings.pandabreath_dragonbreath')}
            onClick={() => {
              if (!unbindFirst()) setPandaBreathFirmware(!db.dragonbreath)
            }}
          />
        </div>
      )}
      {db.enabled && (
        <div class={row}>
          <label for="pandabreath-host">
            <b>{tpl('settings.pandabreath_address', dbName)}</b>
          </label>
          <Input
            id="pandabreath-host"
            value={dbHost}
            placeholder={dbDefault}
            spellcheck={false}
            autocapitalize="off"
            onInput={e => setDbHost(e.currentTarget.value)}
            onKeyDown={e => e.key === 'Enter' && saveDbHost()}
          />
          <Button onClick={saveDbHost}>{t('settings.save_address')}</Button>
        </div>
      )}
      <BreathDisplay link={link} update={setLink} />
    </Card>
  )
}

// This printer's name: the tab title, the header and the Spoolman slot labels. Saved with its own button (it is text).
const PrinterName = () => {
  const saved = printerName.use().name
  const [name, setName] = useState(saved)
  const [busy, setBusy] = useState(false)
  useEffect(() => setName(saved), [saved])
  const valid = printerNameValid(name.trim())
  const save = async () => {
    if (!valid || busy) return
    setBusy(true)
    try {
      await savePrinterName(name.trim())
      notify(t('settings.printer_name_saved'))
    } catch (e) {
      notify(errText(e), 'error')
    } finally {
      setBusy(false)
    }
  }
  return (
    <div class="mt-3 grid gap-1.5 border-t border-edge pt-3" data-printer-name-setting>
      <label class="text-xs font-semibold" for="printer-name">
        {t('settings.printer_name')}
      </label>
      <div class="flex flex-wrap items-center gap-2">
        <Input
          id="printer-name"
          class="max-w-xs"
          value={name}
          maxLength={24}
          placeholder={PRINTER_NAME_DEFAULT}
          spellcheck={false}
          autocapitalize="off"
          aria-invalid={!valid}
          onInput={e => setName(e.currentTarget.value)}
          onKeyDown={e => e.key === 'Enter' && save()}
        />
        <Button onClick={save} disabled={busy || !valid || name.trim() === saved}>
          {t('settings.save_printer_name')}
        </Button>
      </div>
      <small class={cn('text-xs', valid ? 'text-muted' : 'text-amber')}>
        {t(valid ? 'settings.printer_name_hint' : 'settings.printer_name_invalid')}
      </small>
      {name.trim() !== saved && valid && (
        <small class="text-xs text-muted">{t('settings.printer_name_spoolman')}</small>
      )}
    </div>
  )
}

const CameraUrl = () => {
  const [saved, setSaved] = useState(cameraUrlSetting.get)
  const [value, setValue] = useState(saved)
  const valid = cameraUrlSetting.valid(value)
  const save = () => {
    if (!valid) return
    cameraUrlSetting.save(value)
    setSaved(cameraUrlSetting.get())
    setValue(cameraUrlSetting.get())
  }
  return (
    <div class="mt-3 grid gap-1.5 border-t border-edge pt-3">
      <label for="camera-url" class="text-xs font-semibold">
        {t('settings.camera_url')}
      </label>
      <div class="flex flex-wrap items-center gap-2">
        <Input
          id="camera-url"
          class="max-w-xs"
          value={value}
          placeholder="/camera/"
          spellcheck={false}
          autocapitalize="off"
          aria-invalid={!valid}
          aria-describedby="camera-url-hint"
          onInput={e => setValue(e.currentTarget.value)}
          onKeyDown={e => e.key === 'Enter' && save()}
        />
        <Button onClick={save} disabled={!valid || value.trim() === saved}>
          {t('settings.save_address')}
        </Button>
      </div>
      <small id="camera-url-hint" class={cn('text-xs', valid ? 'text-muted' : 'text-amber')}>
        {t('settings.camera_url_hint')}
      </small>
    </div>
  )
}

const Appearance = () => {
  const recovered = preferencesRecovery.use().recovered
  const lang = i18n.get().lang,
    mode = theme.use().mode
  const [cameraRevision, setCameraRevision] = useState(0)
  const customThemes = appearance.use().doc.themes
  const restore = async () => {
    if (!(await ask(t('settings.restore_interface_preferences'), true))) return
    try {
      await saveQuickActions(QUICK_DEFAULTS)
    } catch (e) {
      notify(errText(e), 'error')
      return
    }
    await setPersistentCamera(false)
    cameraUrlSetting.save('')
    setCameraRevision(value => value + 1)
    ;['cc2-language', 'cc2-theme'].forEach(ls.del)
    selectTheme('dark')
    setTheme('dark', true)
    await setLanguage(detectLanguage(), true)
    notify(t('settings.interface_preferences_restored'))
  }
  const lab = 'text-xs font-semibold'
  return (
    <>
      <Card>
        <CardHead icon="palette" title="settings.appearance" sub="settings.interface_and_display_preferences" />
        <div class="grid gap-3 cc2-sm:grid-cols-2">
          <label class={lab}>
            {t('settings.language')}
            <Select class="mt-1.5" value={lang} onChange={e => setLanguage(e.currentTarget.value, true)}>
              {LANGUAGE_OPTIONS.map(([c, n]) => (
                <option key={c} value={c}>
                  {n}
                </option>
              ))}
            </Select>
          </label>
          <label class={lab}>
            {t('settings.theme')}
            <Select
              class="mt-1.5"
              value={mode}
              onChange={e => {
                const value = e.currentTarget.value
                selectTheme(value)
                setTheme(value, true)
              }}
            >
              {THEME_CHOICES.map(x => (
                <option key={x.id} value={x.id}>
                  {x.key ? t(x.key) : x.label}
                </option>
              ))}
              {customThemes.map(x => (
                <option key={x.id} value={x.id}>
                  {x.name}
                </option>
              ))}
            </Select>
          </label>
        </div>
        {recovered && (
          <p role="status" class="mt-2 text-sm text-amber">
            {t('settings.preferences_recovered')}
          </p>
        )}
        <PrinterName />
        <CameraUrl key={cameraRevision} />
        <div class="mt-3 flex flex-wrap items-center gap-2 border-t border-edge pt-3">
          <p class="mr-auto text-xs text-muted">{t('settings.appearance_studio_hint')}</p>
          <Button onClick={() => openAppearance('overview')}>
            <Palette {...G} />
            {t('settings.open_appearance_studio')}
          </Button>
        </div>
      </Card>
      <div class="mt-3 flex flex-wrap items-center gap-3 border-t border-edge pt-3">
        <div class="mr-auto">
          <b>{t('settings.configuration_actions')}</b>
          <br />
          <small class="text-muted">{t('settings.interface_preferences_are_stored')}</small>
        </div>
        <Button variant="danger" onClick={restore}>
          <Undo2 {...G} />
          {t('settings.restore_defaults')}
        </Button>
      </div>
    </>
  )
}

const DiagnosticsExport = () => {
  const [busy, setBusy] = useState(false)
  const download = async () => {
    if (busy) return
    setBusy(true)
    try {
      const report = await collectDiagnostics(request)
      const json = `${JSON.stringify(report, null, 2)}\n`
      if (json.length > 16384) throw Error(t('state.unknown'))
      const blob = new Blob([json], { type: 'application/json;charset=utf-8' })
      const url = URL.createObjectURL(blob)
      const link = document.createElement('a')
      link.href = url
      link.download = `CC2-Control-diagnostics-${new Date().toLocaleDateString('sv-SE')}.json`
      document.body.appendChild(link)
      link.click()
      link.remove()
      window.setTimeout(() => URL.revokeObjectURL(url), 1000)
      notify(t('settings.diagnostics_downloaded'))
    } catch (error) {
      notify(tpl('settings.diagnostics_failed_error', { error: errText(error) }), 'error')
    } finally {
      setBusy(false)
    }
  }
  return (
    <div class="mt-4 border-t border-edge pt-3">
      <p class="mb-3 max-w-2xl text-xs text-muted">{t('settings.diagnostics_help')}</p>
      <Button disabled={busy} onClick={() => void download()}>
        <FileDown {...G} />
        {t('settings.diagnostics_export')}
      </Button>
    </div>
  )
}

export const Settings = () => {
  usePoll(refreshHealth, 5000)
  usePoll(refreshSetup, 5000)
  const tab = TAB_ROUTES.indexOf(nav.use().settings)
  const h = health.use().data
  return (
    <div class="cc2-settings mx-auto max-w-4xl">
      <Page title="common.settings" sub="settings.configure_your_cc2_printer_and">
        <Tabs
          wrap
          items={TABS.map(([Glyph, label]) => ({ id: label, label: t(label), icon: <Glyph {...G} /> }))}
          value={TABS[tab][1]}
          onChange={id => openSettings(TAB_ROUTES[TABS.findIndex(([, label]) => label === id)])}
        />
        <div class="max-w-4xl">
          {tab === 0 && (
            <div class="grid gap-3.5">
              <Network />
              <Connection />
              <TrustedHosts />
              <a class="rounded-md border border-edge bg-card p-4 text-cyan" href="/access">
                {navigator.language.startsWith('it')
                  ? 'Password del pannello e disconnessione'
                  : 'Panel password and sign out'}
              </a>
            </div>
          )}
          {tab === 1 && (
            <>
              <AutoLight />
              <Integrations />
              <PrinterOptions />
              <Experiments />
            </>
          )}
          {tab === 2 && <Appearance />}
          {tab === 4 && <Updates />}
          {tab === 5 && <Backup />}
          {tab === 3 && (
            <Card>
              <CardHead icon="info" title="settings.about" />
              <p class="mb-4 max-w-2xl text-[13px] leading-relaxed">{t('settings.cc2_control_is_the_local_control')}</p>
              <div class="grid min-w-0 max-w-2xl grid-cols-1 gap-2 text-xs cc2-sm:grid-cols-[190px_minmax(0,1fr)]">
                <Kv k="settings.version" v={h?.version || '—'} />
                <FirmwareVersionRows />
                <Kv
                  text="GitHub"
                  v={
                    <a
                      href="https://github.com/Neme77/centauri-carbon-2-community"
                      target="_blank"
                      rel="noopener noreferrer"
                      class="inline-flex items-center gap-2 font-normal text-cyan underline-offset-2 hover:underline"
                    >
                      <GithubIcon class="size-4" />
                      Neme77/centauri-carbon-2-community
                    </a>
                  }
                />
                <Kv
                  k="settings.libraries"
                  v={<span class="font-normal">{t('settings.preact_tailwind_css_lucide_icons')}</span>}
                />
              </div>
              <DiagnosticsExport />
            </Card>
          )}
        </div>
      </Page>
    </div>
  )
}
