import { useCallback, useEffect, useRef, useState } from 'preact/hooks'
import { createPortal } from 'preact/compat'
import { ChevronDown, Radio, ScanLine } from 'lucide-preact'
import { Button } from '@/components/ui/button'
import { Select } from '@/components/ui/field'
import { request, post, errText, notify } from '@/lib/api'
import { ask } from '@/lib/confirm'
import { t, tpl } from '@/lib/i18n'
import { usePoll } from '@/lib/poll'
import { rfidHostRecord, rfidLifecycle } from '@/lib/rfid-lifecycle'
import { canvas, canvasHex, refreshCanvas } from '@/lib/canvas'

type Preview = {
  uid: string
  material: string
  color: string
  brand: string
  sku: string
  diameter: number
  nozzle_min: number
  nozzle_max: number
  bed_min: number
  bed_max: number
}
type Status = {
  installed: boolean
  ready: boolean
  busy: boolean
  armed: boolean
  state: string
  reason?: string
  error?: string
  generation: number
  preview: Preview | null
}
export const RfidScan = ({
  idle,
  toggleTarget,
  checkOnly = false,
}: {
  idle: boolean
  toggleTarget: HTMLElement | null
  checkOnly?: boolean
}) => {
  const [status, setStatus] = useState<Status | null>(null)
  const { data: lifecycle } = rfidLifecycle.use()
  const [slot, setSlot] = useState('')
  const [sending, setSending] = useState(false)
  const [expanded, setExpanded] = useState(checkOnly)
  const [attempt, setAttempt] = useState<{ record: string; scan: number } | null>(null)
  const record = rfidHostRecord(lifecycle)
  useEffect(() => {
    if (
      attempt &&
      (!idle ||
        record !== attempt.record ||
        !status ||
        status.generation !== attempt.scan ||
        status.error ||
        (!status.busy && (status.state !== 'preview' || !status.ready || !status.preview)))
    )
      setAttempt(null)
  }, [attempt, idle, record, status])
  const [assigned, setAssigned] = useState<{ slot: number; material: string; color: string } | null>(null)
  const nativeCanvas = canvas.use()
  const lock = useRef(false)
  const sequence = useRef(0)
  const refresh = useCallback(async () => {
    const version = ++sequence.current
    try {
      const current = await request('/api/rfid')
      if (sequence.current === version) setStatus(current)
    } catch {
      if (sequence.current === version) setStatus(null)
    }
  }, [])
  usePoll(refresh, status?.busy ? 700 : 3000)
  const action = async (command: string) => {
    if (lock.current) return
    lock.current = true
    setSending(true)
    try {
      if (checkOnly) setAttempt(null)
      if (checkOnly && command !== 'scan' && command !== 'cancel') return false
      if (checkOnly && command === 'scan') {
        if (
          !record ||
          !idle ||
          status?.installed !== true ||
          status.ready !== true ||
          status.busy !== false ||
          status.preview !== null ||
          !Number.isSafeInteger(status.generation) ||
          status.generation < 0 ||
          status.generation >= 0xffffffff
        )
          return false
        const current = await request('/api/rfid/lifecycle')
        const before = await request('/api/rfid')
        if (
          before?.ready !== true ||
          before.installed !== true ||
          before.busy !== false ||
          before.preview !== null ||
          before.generation !== status.generation ||
          location.hash !== '#canvas/rfid' ||
          rfidHostRecord(current) !== record ||
          rfidHostRecord(rfidLifecycle.get().data) !== record
        ) {
          notify(t('rfid.check_unknown'), 'error')
          await refresh()
          return false
        }
      }
      const accepted = await post('/api/rfid/action', command)
      if (
        checkOnly &&
        command === 'scan' &&
        record &&
        status &&
        accepted?.installed === true &&
        accepted.generation === status.generation + 1 &&
        accepted.busy === true &&
        accepted.state === 'scanning' &&
        accepted.preview === null
      ) {
        ++sequence.current
        setStatus(accepted)
        setAttempt({ record, scan: accepted.generation })
      }
      await refresh()
      return true
    } catch (e) {
      notify(errText(e), 'error')
      await refresh()
      return false
    } finally {
      lock.current = false
      setSending(false)
    }
  }
  if (checkOnly && !status)
    return (
      <p role="status" class="text-sm text-muted">
        {t('rfid.not_ready')}
      </p>
    )
  if (!status?.installed && !lifecycle?.installed) return null
  if (!status) return null
  const preview = status.preview
  const verifiedRead =
    checkOnly &&
    idle &&
    attempt &&
    record === attempt.record &&
    status.generation === attempt.scan &&
    status.installed === true &&
    status.ready === true &&
    status.busy === false &&
    status.state === 'preview' &&
    !status.error &&
    preview?.brand === 'Anycubic' &&
    /^[a-fA-F0-9]{16}$/.test(preview.uid) &&
    !!preview.material &&
    !!preview.sku &&
    /^#[a-fA-F0-9]{6}$/.test(preview.color)
  const canApply = !checkOnly && idle && status.ready && !status.busy && Boolean(preview) && /^[0-3]$/.test(slot)
  const apply = async () => {
    if (!canApply || sending) return
    const generation = status.generation
    const chosen = Number(slot)
    const captured = preview
    if (!(await ask(tpl('rfid.confirm', { slot: chosen + 1, material: preview?.material || '' })))) return
    if (await action(`apply:${generation}:${chosen}`)) {
      if (captured) setAssigned({ slot: chosen, material: captured.material, color: captured.color })
      notify(t('rfid.submitted'))
      setSlot('')
      await refreshCanvas()
    }
  }
  const tray = assigned && nativeCanvas.model?.connected ? nativeCanvas.model.trays[assigned.slot] : null
  const reported = Boolean(
    assigned &&
      tray &&
      (tray.filament_type === assigned.material || tray.filament_name === assigned.material) &&
      tray.filament_color &&
      canvasHex(tray.filament_color, assigned.slot) === assigned.color.toUpperCase()
  )
  const present = tray ? Number(tray.status) > 0 : null
  const toggle = (
    <div class="flex items-center gap-2">
      {!expanded && (status.busy || preview || assigned) && (
        <span class="text-xs text-cyan">
          {t(status.busy ? 'rfid.scanning' : assigned ? 'rfid.read_complete' : 'rfid.captured')}
        </span>
      )}
      <Button
        data-rfid-toggle
        title={t('rfid.title')}
        aria-expanded={expanded}
        aria-controls="cc2-rfid-panel"
        onClick={() => setExpanded(value => !value)}
      >
        <ScanLine size={16} /> {t('rfid.short_title')}
        <ChevronDown size={16} class={expanded ? 'rotate-180' : ''} />
      </Button>
    </div>
  )
  return (
    <div class={expanded ? 'mt-3.5 border-t border-edge pt-3.5' : undefined} data-rfid-scan>
      {!checkOnly && toggleTarget && createPortal(toggle, toggleTarget)}
      <div id="cc2-rfid-panel" hidden={!expanded}>
        <h3 class="mb-2 text-base font-semibold">{t('rfid.title')}</h3>
        <p class="text-xs text-muted">{t(checkOnly ? 'rfid.check_hint' : 'rfid.hint')}</p>
        {!status.ready && (
          <p role="status" class="mt-2 text-xs text-amber" data-rfid-blocked>
            {t(
              status.reason === 'nozzle_hot'
                ? 'rfid.nozzle_hot'
                : status.reason === 'bed_hot'
                  ? 'rfid.bed_hot'
                  : status.reason === 'heaters_on'
                    ? 'rfid.heaters_on'
                    : status.reason === 'stale_telemetry'
                      ? 'rfid.wait_fresh'
                      : 'rfid.not_ready'
            )}
          </p>
        )}
        <div class="mt-3.5 flex flex-wrap gap-2">
          <Button
            data-rfid-start
            disabled={
              !idle ||
              !status.ready ||
              status.busy ||
              sending ||
              (checkOnly && (!record || !status.installed || !!preview))
            }
            onClick={() => {
              setSlot('')
              setAssigned(null)
              void action('scan')
            }}
          >
            <ScanLine size={16} /> {t('rfid.scan')}
          </Button>
          {(status.busy || preview) && (!checkOnly || (attempt && attempt.scan === status.generation)) && (
            <Button data-rfid-cancel disabled={sending} onClick={() => void action('cancel')}>
              {t('common.cancel')}
            </Button>
          )}
        </div>
        <p role="status" class="mt-2 text-sm" data-rfid-state>
          {status.busy ? (
            <span class="inline-flex items-center gap-2">
              <Radio size={16} />{' '}
              {t(
                status.state === 'cancelled' || status.state === 'state_changed'
                  ? 'rfid.cancelling'
                  : status.armed
                    ? 'rfid.armed'
                    : 'rfid.preparing'
              )}
            </span>
          ) : checkOnly ? (
            <span data-rfid-read-result={verifiedRead ? 'observed' : 'unconfirmed'}>
              {t(
                verifiedRead
                  ? 'rfid.check_success'
                  : preview && !attempt
                    ? 'rfid.check_previous'
                    : record && !preview && (status.state === 'idle' || status.state === 'cancelled')
                      ? 'rfid.idle'
                      : 'rfid.check_unknown'
              )}
            </span>
          ) : (
            t(
              preview
                ? 'rfid.preview_ready'
                : status.state === 'submitted'
                  ? 'rfid.submitted'
                  : status.state === 'idle' || status.state === 'cancelled'
                    ? 'rfid.idle'
                    : 'rfid.failed'
            )
          )}
        </p>
        {assigned && (
          <div class="mt-3.5 rounded-md border border-edge p-3 text-sm" data-rfid-assignment>
            <p class="font-semibold">{tpl('rfid.assignment_title', { slot: assigned.slot + 1 })}</p>
            <dl class="mt-2 grid grid-cols-2 gap-x-4 gap-y-1">
              <dt>{t('rfid.metadata')}</dt>
              <dd data-rfid-metadata>{t(reported ? 'rfid.metadata_reported' : 'rfid.metadata_pending')}</dd>
              <dt>{t('rfid.presence')}</dt>
              <dd data-rfid-presence>
                {t(present === null ? 'rfid.presence_unknown' : present ? 'rfid.present' : 'rfid.absent')}
              </dd>
            </dl>
            <p class="mt-2 text-xs text-muted">{t('rfid.presence_hint')}</p>
          </div>
        )}
        {status.error && (
          <p class="mt-2 text-xs text-amber" data-rfid-error>
            {t(
              status.error === 'operation_locked'
                ? 'rfid.locked'
                : status.error === 'scan_deadline_expired'
                  ? 'rfid.expired'
                  : 'rfid.capture_error'
            )}
            <span class="ml-2 font-mono">{status.error}</span>
          </p>
        )}
        {!checkOnly && preview && (
          <div class="mt-3.5 grid gap-3.5" data-rfid-preview>
            <div class="flex flex-wrap items-center gap-3.5">
              <span class="h-8 w-8 rounded-md border border-edge" style={{ backgroundColor: preview.color }} />
              <strong>
                {preview.brand} · {preview.material}
              </strong>
              <span class="font-mono text-sm">{preview.color}</span>
            </div>
            <dl class="grid grid-cols-2 gap-x-4 gap-y-1 text-sm">
              <dt>{t('rfid.product')}</dt>
              <dd>{preview.sku}</dd>
              <dt>{t('rfid.diameter')}</dt>
              <dd>{preview.diameter} mm</dd>
              <dt>{t('rfid.nozzle')}</dt>
              <dd>
                {preview.nozzle_min}–{preview.nozzle_max} °C
              </dd>
              <dt>{t('rfid.bed')}</dt>
              <dd>
                {preview.bed_min}–{preview.bed_max} °C
              </dd>
              <dt>{t('rfid.weight')}</dt>
              <dd>{t('rfid.unknown')}</dd>
            </dl>
            <p class="text-xs text-muted">{t('rfid.applies')}</p>
            <label class="grid gap-2">
              {t('rfid.slot')}
              <Select data-rfid-slot value={slot} onChange={e => setSlot(e.currentTarget.value)}>
                <option value="">{t('rfid.choose_slot')}</option>
                {[0, 1, 2, 3].map(i => (
                  <option key={i} value={String(i)}>
                    {tpl('common.slot_n', { n: i + 1 })}
                  </option>
                ))}
              </Select>
            </label>
            <Button data-rfid-apply variant="primary" disabled={!canApply || sending} onClick={apply}>
              {t('rfid.apply')}
            </Button>
          </div>
        )}
      </div>
    </div>
  )
}
