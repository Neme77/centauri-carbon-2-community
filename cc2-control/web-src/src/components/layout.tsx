import { Fragment } from 'preact'
import { openJobs, queue, refreshQueue } from '@/lib/queue'
import { usePoll } from '@/lib/poll'
import { useEffect, useRef, useState } from 'preact/hooks'
import { cn } from '@/lib/utils'
import { CanvasIcon } from '@/components/canvas-icon'
import { UpdateNotice } from '@/components/update-notice'
import { HeaderTitle } from '@/components/header-title'
import { PrinterIcon } from '@/components/printer-icon'
import {
  Menu,
  RotateCw,
  Files as FilesIcon,
  Flame,
  Gauge,
  Grid3x3,
  History,
  ListChecks,
  ListOrdered,
  Ruler,
  Settings,
  SlidersHorizontal,
  Palette,
  PanelLeftClose,
  PanelLeftOpen,
  Spool,
  SquareTerminal,
  TriangleAlert,
  X,
} from 'lucide-preact'
import { Dot } from '@/components/ui/badge'
import { customPrinterName, type Key, printerName, t, tpl } from '@/lib/i18n'
import { control, errText, notify, post, toast } from '@/lib/api'
import { ask } from '@/lib/confirm'
import { printerError, printerRequest, statusTitle } from '@/lib/machine'
import { pandabreath, pandabreathName } from '@/lib/pandabreath'
import {
  consoleStatus,
  refreshPrinter,
  health,
  menu,
  mobileMenu,
  nav,
  printer,
  toggleMenu,
  view,
  type Page,
} from '@/lib/state'

// Same query as the compact layout in index.css.
const COMPACT = '(max-width: 900px) and (orientation: portrait), (max-height: 500px) and (orientation: landscape)'
type NavIcon = typeof Gauge | typeof CanvasIcon
const items: [Page, NavIcon, Key][] = [
  ['dashboard', Gauge, 'app.dashboard'],
  ['control', SlidersHorizontal, 'common.control'],
  ['job', ListChecks, 'common.job'],
  ['files', FilesIcon, 'common.files'],
  ['queue', ListOrdered, 'queue.title'],
  ['history', History, 'common.history'],
  ['bed', Grid3x3, 'common.bed_levelling'],
  ['calibrations', Ruler, 'common.calibrations'],
  ['canvas', CanvasIcon, 'common.canvas'],
  ['spools', Spool, 'spools.title'],
  ['pandabreath', Flame, 'common.pandabreath'],
  ['console', SquareTerminal, 'common.console'],
  ['appearance', Palette, 'appearance.title'],
  ['settings', Settings, 'common.settings'],
]

// A separator is drawn before these pages: monitor | operate | calibrate | system.
const groupStart: Page[] = ['control', 'bed', 'console', 'appearance']

// Hold for one second to trigger the emergency stop; a plain click only explains how.
const EStop = () => {
  const [holding, setHolding] = useState(false)
  const timer = useRef(0),
    fired = useRef(false)
  const cancel = () => {
    clearTimeout(timer.current)
    timer.current = 0
    setHolding(false)
  }
  const start = (e: Event) => {
    if (e.type === 'keydown' && !['Enter', ' '].includes((e as KeyboardEvent).key)) return
    e.preventDefault()
    if (e.type === 'keydown' && (e as KeyboardEvent).repeat) return
    cancel()
    fired.current = false
    setHolding(true)
    timer.current = window.setTimeout(async () => {
      timer.current = 0
      fired.current = true
      setHolding(false)
      if (await control('system:emergency_stop')) await refreshPrinter()
    }, 1000)
  }
  return (
    <button
      type="button"
      aria-label={t('app.hold_for_emergency_stop')}
      onPointerDown={start}
      onPointerUp={cancel}
      onPointerCancel={cancel}
      onPointerLeave={cancel}
      onKeyDown={start}
      onKeyUp={cancel}
      onBlur={cancel}
      onContextMenu={e => e.preventDefault()}
      onClick={e => {
        e.preventDefault()
        if (!fired.current) notify(t('app.hold_emergency_stop_for_one_second'))
      }}
      class="cc2-emergency-stop relative flex h-11 shrink-0 touch-none select-none items-center justify-center overflow-hidden rounded-lg border border-red bg-red/10 px-2 font-bold text-red md:px-3"
    >
      <i
        class={cn(
          'absolute inset-y-0 left-0 bg-red/30',
          holding ? 'w-full transition-[width] duration-1000 ease-linear' : 'w-0'
        )}
      />
      <span class="relative flex items-center gap-1.5">
        <TriangleAlert size={20} strokeWidth={1.75} />
        <span class="cc2-header-action-label hidden md:inline">{t('app.emergency_stop')}</span>
      </span>
    </button>
  )
}

const idleRestartReady = (d: any) => {
  const heater = (v: any, limit: number) =>
    Number.isFinite(v?.temperature) && v.temperature > 0 && v.temperature < limit && v.target === 0
  return (
    d?.connected === true &&
    d.machine?.status === 1 &&
    d.recovery?.available === false &&
    d.recovery.reboot_pending === false &&
    Number.isFinite(d.last_message_age) &&
    d.last_message_age >= 0 &&
    d.last_message_age <= 15 &&
    !view(d).paused &&
    !view(d).printing &&
    !d.z_offset?.pending &&
    heater(d.extruder, 50) &&
    heater(d.heater_bed, 40) &&
    d.tuning?.live_velocity === 0
  )
}

const RestartPrinter = () => {
  const { data, ok } = printer.use()
  const [busy, setBusy] = useState(false)
  const [armed, setArmed] = useState(false)
  const ticket = useRef<{ token: string; until: number } | null>(null)
  const lock = useRef(false)
  const session = useRef(0)
  const pending = !!data?.recovery?.reboot_pending
  const emergency = ok && !!data?.recovery?.available && !pending
  const ready = ok && idleRestartReady(data)
  const allowed = emergency || (ready && armed)
  const wasPending = useRef(false)
  const clear = () => {
    ticket.current = null
    ++session.current
    setArmed(false)
  }
  useEffect(() => {
    if (!ready) clear()
  }, [ready])
  useEffect(() => {
    if (wasPending.current && ok && !pending && data?.recovery?.error && data.recovery.error !== 'none') {
      notify(t('recovery.idle_blocked'), 'error')
    }
    wasPending.current = pending
  }, [pending, ok, data?.recovery?.error])
  useEffect(() => {
    const hide = () => {
      if (document.hidden) clear()
    }
    document.addEventListener('visibilitychange', hide)
    return () => {
      document.removeEventListener('visibilitychange', hide)
      ++session.current
      ticket.current = null
    }
  }, [])
  useEffect(() => {
    if (!armed || !ticket.current) return
    const id = window.setTimeout(clear, Math.max(0, ticket.current.until - performance.now()))
    return () => clearTimeout(id)
  }, [armed])
  const safeNow = () => {
    const p = printer.get()
    return !document.hidden && p.ok && performance.now() - p.at <= 8000 && idleRestartReady(p.data)
  }
  const toggle = async () => {
    if (lock.current) return
    if (armed) return clear()
    if (!safeNow()) return notify(t('recovery.idle_blocked'), 'error')
    const stamp = ++session.current
    const until = performance.now() + 30000
    lock.current = true
    setBusy(true)
    try {
      const result = await post('/api/recovery/idle-reboot', 'ARM_IDLE_REBOOT')
      if (
        stamp !== session.current ||
        !safeNow() ||
        result?.expires_in !== 30 ||
        typeof result.token !== 'string' ||
        !/^[a-f0-9]{32}$/.test(result.token)
      ) {
        clear()
        notify(t('recovery.idle_blocked'), 'error')
        return
      }
      ticket.current = { token: result.token, until }
      setArmed(true)
      notify(t('recovery.idle_armed'))
    } catch (e) {
      clear()
      notify(tpl('common.rejected_error', { error: errText(e) }), 'error')
    } finally {
      lock.current = false
      setBusy(false)
    }
  }
  const restart = async () => {
    if (!allowed || lock.current) return
    const saved = ticket.current
    lock.current = true
    setBusy(true)
    try {
      const confirmation = emergency
        ? data?.recovery?.dump
          ? 'recovery.dump_confirm'
          : 'recovery.confirm'
        : 'recovery.idle_confirm'
      if (!(await ask(t(confirmation), true))) return
      if (emergency) {
        const p = printer.get()
        if (!p.ok || !p.data?.recovery?.available || p.data.recovery.reboot_pending) return
        await post('/api/recovery/reboot', 'REBOOT_AFTER_EMERGENCY')
      } else {
        if (!saved || saved !== ticket.current || !safeNow() || performance.now() >= saved.until) {
          notify(t('recovery.idle_blocked'), 'error')
          return
        }
        clear()
        await post('/api/recovery/idle-reboot', 'REBOOT_IDLE:' + saved.token)
      }
      notify(t('recovery.restarting'))
      await refreshPrinter()
    } catch (e) {
      notify(tpl('common.rejected_error', { error: errText(e) }), 'error')
    } finally {
      clear()
      lock.current = false
      setBusy(false)
    }
  }
  const hint = t(!ready ? 'recovery.idle_blocked' : armed ? 'recovery.idle_armed' : 'recovery.idle_arm')
  return (
    <div
      data-cc2-restart
      class={cn(
        'cc2-restart flex h-11 shrink-0 items-center rounded-lg border',
        armed && ready ? 'border-cyan bg-cyan/10' : 'border-edge'
      )}
    >
      <button
        type="button"
        data-restart-button
        disabled={!allowed || busy}
        onClick={restart}
        title={allowed ? t('recovery.restart') : hint}
        aria-label={t('recovery.restart')}
        class="flex h-full shrink-0 items-center justify-center gap-2 rounded-lg px-3 text-fg hover:enabled:text-cyan disabled:opacity-40"
      >
        <RotateCw size={20} strokeWidth={1.75} />
        <span class="cc2-header-action-label hidden md:inline">{t('recovery.restart')}</span>
      </button>
      {!emergency && (
        <button
          type="button"
          role="switch"
          aria-checked={armed && ready}
          aria-label={t('recovery.idle_arm')}
          title={hint}
          data-restart-arm
          disabled={!ready || busy}
          onClick={toggle}
          class="flex h-full items-center justify-center rounded-r-lg px-2 disabled:opacity-40"
        >
          <span class="cc2-restart-track" aria-hidden="true">
            <span />
          </span>
        </button>
      )}
    </div>
  )
}

export const Sidebar = () => {
  usePoll(refreshQueue, 20000)
  const queued = openJobs(queue.use().data).length
  const { page } = nav.use()
  const h = health.use().data
  // Trays whose new filament still waits for "which spool is this?".
  const questions = printer.use().data?.spools?.questions?.length || 0
  const { collapsed } = menu.use()
  const { open } = mobileMenu.use()
  const pb = pandabreath.use() // optional page, off unless turned on; named after the firmware
  const aside = useRef<HTMLElement>(null)
  useEffect(() => {
    if (!open) {
      if (aside.current?.contains(document.activeElement)) document.getElementById('cc2-menu-toggle')?.focus()
      return
    }
    const media = matchMedia(COMPACT)
    const close = () => mobileMenu.set({ open: false })
    const closeOnEscape = (e: KeyboardEvent) => {
      if (e.key === 'Escape') close()
      if (e.key === 'Tab') {
        const toggle = document.getElementById('cc2-menu-toggle')
        const links = Array.from(aside.current?.querySelectorAll<HTMLAnchorElement>('a') || [])
        const targets = [toggle, ...links].filter((el): el is HTMLElement => Boolean(el?.getClientRects().length))
        const current = targets.indexOf(document.activeElement as HTMLElement)
        if (targets.length && (current < 0 || (e.shiftKey ? current === 0 : current === targets.length - 1))) {
          e.preventDefault()
          targets[e.shiftKey ? targets.length - 1 : 0].focus()
        }
      }
    }
    const changed = () => {
      if (!media.matches) close()
    }
    const oldOverflow = document.body.style.overflow
    document.body.style.overflow = 'hidden'
    aside.current?.querySelector<HTMLAnchorElement>('a')?.focus()
    document.addEventListener('keydown', closeOnEscape)
    media.addEventListener('change', changed)
    return () => {
      document.body.style.overflow = oldOverflow
      document.removeEventListener('keydown', closeOnEscape)
      media.removeEventListener('change', changed)
    }
  }, [open])
  return (
    <>
      {open && (
        <button
          type="button"
          class="cc2-menu-backdrop"
          aria-label={t('app.collapse_menu')}
          onClick={() => mobileMenu.set({ open: false })}
        />
      )}

      <aside
        id="cc2-navigation"
        aria-label={t('app.sidebar')}
        ref={aside}
        class={cn(
          'cc2-sidebar',
          open && 'cc2-sidebar-open',
          'fixed bottom-0 left-0 top-17 z-20 flex w-15.5 flex-col border-r border-edge bg-panel transition-[width]',
          !collapsed && 'md:w-52'
        )}
      >
        <nav
          class="mt-2 grid min-h-0 flex-1 content-start gap-0.5 overflow-y-auto overflow-x-hidden"
          aria-label={t('app.main_navigation')}
        >
          {items
            .filter(([p]) => p !== 'pandabreath' || pb.enabled)
            .map(([p, Glyph, item]) => {
              const label = p === 'pandabreath' ? pandabreathName(pb) : item
              return (
                <Fragment key={p}>
                  {groupStart.includes(p) && <hr key={`sep-${p}`} class="cc2-nav-sep" />}
                  <a
                    href={`#${p}`}
                    onClick={() => mobileMenu.set({ open: false })}
                    aria-current={page === p ? 'page' : undefined}
                    title={t(label)}
                    class={cn(
                      'cc2-nav-link relative flex h-11 items-center gap-3 border-l-4 border-transparent pl-[14px] text-[13.5px] hover:bg-field', // same icon x collapsed or not
                      page === p && 'border-cyan bg-field text-cyan'
                    )}
                  >
                    <Glyph size={20} strokeWidth={1.75} class="shrink-0" />
                    {p === 'spools' && questions > 0 && (
                      <i
                        class="absolute left-7 top-2 size-2.5 rounded-full bg-amber ring-2 ring-panel"
                        title={t('spools.question_tag')}
                        aria-hidden="true"
                      />
                    )}
                    {p === 'queue' && queued > 0 && (
                      <span
                        data-queue-count
                        class="absolute left-8 top-2 min-w-4 rounded-full bg-cyan px-1 text-center text-xs font-semibold leading-4 text-ink"
                        aria-hidden="true"
                      >
                        {queued}
                      </span>
                    )}
                    {/* Always rendered: the sidebar width transition clips it progressively; invisible only starts once collapsed. */}
                    <span
                      class={cn('hidden whitespace-nowrap transition-[visibility] md:inline', collapsed && 'invisible')}
                    >
                      {t(label)}
                    </span>
                  </a>
                </Fragment>
              )
            })}
        </nav>
        <div class="mt-auto hidden shrink-0 border-t border-edge md:block">
          <button
            type="button"
            onClick={toggleMenu}
            aria-expanded={!collapsed}
            title={t(collapsed ? 'app.expand_menu' : 'app.collapse_menu')}
            class="flex h-11 w-full items-center gap-3.5 overflow-hidden pl-[19px] text-muted hover:bg-field hover:text-fg"
          >
            {collapsed ? (
              <PanelLeftOpen size={22} strokeWidth={1} class="shrink-0" />
            ) : (
              <PanelLeftClose size={22} strokeWidth={1} class="shrink-0" />
            )}
            <span class={cn('whitespace-nowrap transition-[visibility]', collapsed && 'invisible')}>
              {t('app.collapse_menu')}
            </span>
          </button>
          {/* Always rendered so the button above keeps the same y when the menu collapses. */}
          <div
            class={cn(
              'h-7 overflow-hidden whitespace-nowrap px-5 pb-3 text-center text-xs text-muted transition-[visibility]',
              collapsed && 'invisible'
            )}
          >
            {t('app.version')} <b class="font-medium tabular-nums text-fg">{h ? `${h.version}` : '—'}</b>
          </div>
        </div>
      </aside>
    </>
  )
}

export const Topbar = () => {
  const { open } = mobileMenu.use()
  const { data: d, ok } = printer.use()
  const v = view(d)
  consoleStatus.use()
  const title = statusTitle(v.state)
  // The state under "CC2" is only shown while the link is healthy; otherwise it could be stale or unknown.
  // One link indicator: CC2 Control reachable → MQTT session up → printer messages recent (3 missed 10 s heartbeats = stale).
  const link: ['green' | 'amber' | 'red', Key] = !ok
    ? ['red', 'app.printer_unreachable']
    : !d
      ? ['amber', 'app.connecting_to_the_printer']
      : !d.connected
        ? ['red', 'app.reconnecting_to_the_printer']
        : d.last_message_age < 0 || d.last_message_age > 30
          ? ['amber', 'app.waiting_for_the_printer']
          : ['green', 'app.printer_connected']
  return (
    <header class="cc2-topbar fixed inset-x-0 top-0 z-30 flex h-17 items-center justify-between gap-4 border-b border-edge bg-panel px-4 md:px-5 xl:pl-2">
      <button
        type="button"
        id="cc2-menu-toggle"
        class="cc2-mobile-menu hidden h-11 w-11 shrink-0 items-center justify-center rounded-md border border-edge"
        aria-label={t(open ? 'app.collapse_menu' : 'app.expand_menu')}
        aria-expanded={open}
        aria-controls="cc2-navigation"
        onClick={() => mobileMenu.set({ open: !open })}
      >
        <Menu size={22} strokeWidth={1.75} />
      </button>
      <HeaderTitle />
      <div class="cc2-header-actions flex shrink-0 items-center gap-2">
        <div class="cc2-header-status flex h-11 items-center gap-2 rounded-lg border border-edge px-3 font-medium">
          <PrinterIcon class="hidden size-6 sm:block" />
          <div>
            {link[0] === 'green' ? (
              <>
                {title.text}
                {!title.replaced && v.detail && <span class="hidden md:inline"> · {v.detail}</span>}
                {v.active ? ` · ${Math.round(v.progress)}%` : ''}
              </>
            ) : (
              '—'
            )}
          </div>
        </div>
        <div class="cc2-header-link hidden h-11 items-center gap-2 rounded-lg border border-edge px-3 sm:flex">
          <Dot c={link[0]} />
          {t(link[1])}
        </div>
        <UpdateNotice />
        <span class="cc2-header-divider hidden sm:block" aria-hidden="true" />
        <EStop />
        <RestartPrinter />
      </div>
      {v.active && (
        <div
          class="absolute inset-x-0 bottom-0 h-1 bg-edge"
          role="progressbar"
          aria-label={t('app.print_progress')}
          aria-valuenow={Math.round(v.progress)}
        >
          <i class="block h-full bg-cyan transition-[width]" style={{ width: `${v.progress}%` }} />
        </div>
      )}
    </header>
  )
}

// Keeps the browser tab title informative: current page, and print progress while a job runs.
export const TitleSync = () => {
  const { page } = nav.use()
  const v = view(printer.use().data)
  const label = items.find(i => i[0] === page)?.[2] ?? 'app.dashboard'
  // A printer with a name of its own is named in the tab, so several printers' tabs can be told apart.
  const name = customPrinterName(printerName.use().name)
  document.title = `${v.active ? `${Math.round(v.progress)}% · ` : ''}${t(label)} · ${name || 'Centauri Carbon 2'}`
  return null
}

// The printer answers CC2 Control's MQTT requests after the HTTP request has returned; each new refusal
// is shown once. An old refusal seen when the page opens is not news.
export const RefusalWatcher = () => {
  const refusal = printer.use().data?.printer_error
  const seen = useRef<number | null>(null)
  useEffect(() => {
    if (!refusal || refusal.sequence === seen.current) return
    const first = seen.current === null
    seen.current = refusal.sequence
    if (first && Number(refusal.age) > 15) return
    notify(
      tpl('printer.refused', {
        request: printerRequest(Number(refusal.method)),
        error: printerError(Number(refusal.code)),
        code: Number(refusal.code),
      }),
      'error'
    )
  }, [refusal?.sequence])
  return null
}

export const Toast = () => {
  const { text, n, tone } = toast.use()
  const [show, setShow] = useState(false)
  useEffect(() => {
    if (!n || !text) {
      setShow(false)
      return
    }
    setShow(true)
    const id = setTimeout(() => setShow(false), tone === 'error' ? 7000 : 3600)
    return () => clearTimeout(id)
  }, [n, text, tone])
  return show && text ? (
    <div
      role={tone === 'error' ? 'alert' : 'status'}
      class={cn(
        'cc2-toast fixed bottom-6 left-1/2 z-[70] flex max-w-[90%] -translate-x-1/2 items-center gap-3 rounded-lg border bg-panel py-3 pl-5 pr-3 shadow-pop',
        tone === 'error' ? 'border-red text-red' : 'border-cyan'
      )}
    >
      <span>{text}</span>
      <button
        type="button"
        onClick={() => setShow(false)}
        aria-label={t('app.dismiss')}
        title={t('app.dismiss')}
        class="rounded p-1 hover:bg-field"
      >
        <X size={16} strokeWidth={1} />
      </button>
    </div>
  ) : null
}

// Official text from wiki.elegoo.com/en/centauri-carbon-2-combo/errorcode-<page>, shown when the native message is empty.
const ERROR_TEXT: Record<number, [Key, string]> = {
  101: ['printer.error_101', '101'],
  102: ['printer.error_102', '102'],
  103: ['printer.error_103', '103'],
  104: ['printer.error_104', '104'],
  109: ['printer.error_109', '109'],
  205: ['printer.error_205', '205-206'],
  206: ['printer.error_206', '205-206'],
  304: ['printer.error_304', '304'],
  605: ['printer.error_605', '605'],
  701: ['printer.error_701', '701'],
  702: ['printer.error_702', '702'],
  703: ['printer.error_703', '703'],
  704: ['printer.error_704', '704'],
  705: ['printer.error_705', '705'],
  706: ['printer.error_706', '706'],
  707: ['printer.error_707', '707'],
  801: ['printer.error_801', '801'],
  802: ['printer.error_802', '802'],
  1101: ['printer.error_1101', '1101'],
  1102: ['printer.error_1102', '1102'],
  1211: ['printer.error_1211', '1211'],
  1220: ['printer.error_1220', '1220'],
  1231: ['printer.error_1231', '1231'],
  1241: ['printer.error_1241', '1241'],
  1242: ['printer.error_1242', '1242'],
  1243: ['printer.error_1243', '1243'],
  1251: ['printer.error_1251', '1251'],
  1252: ['printer.error_1252', '1252'],
  1263: ['printer.error_1263', '1263'],
  1264: ['printer.error_1264', '1263'],
  1265: ['printer.error_1265', '1265'],
  1266: ['printer.error_1266', '1266-1267'],
  1267: ['printer.error_1266', '1266-1267'],
  2002: ['printer.error_2002', '2003'],
  2003: ['printer.error_2003', '2003'],
}

// No extra poll: retain the latest native event in the existing printer response.
export const PrinterReport = () => {
  const { data, ok } = printer.use()
  const report = data?.printer_alert ?? data?.printer_report
  const storageKey = 'cc2-printer-report-seen'
  const eventId = report?.event_id ?? (report ? String(report.sequence) : '')
  const [dismissed, setDismissed] = useState<string | null>(() => {
    try {
      return localStorage.getItem(storageKey)
    } catch {
      return null
    }
  })
  const dismiss = () => {
    setDismissed(eventId)
    try {
      localStorage.setItem(storageKey, eventId)
    } catch {
      // Storage restrictions must not prevent showing printer errors.
    }
  }
  if (!report || (report.level !== 1 && report.level !== 2) || dismissed === eventId) return null
  const known = ERROR_TEXT[report.code]
  const title =
    report.level === 3
      ? 'printer.report_resume'
      : report.level === 2
        ? 'printer.report_critical'
        : report.level === 1
          ? 'printer.report_warning'
          : 'printer.report_info'
  return (
    <section role="alert" data-testid="printer-report" class="mb-4 rounded-lg border border-warning bg-panel p-4">
      <div class="flex items-start justify-between gap-3">
        <strong>
          {t(title)} · {tpl('printer.report_code', { code: report.code })}
        </strong>
        <button type="button" aria-label={t('printer.report_dismiss')} onClick={dismiss}>
          <X size={18} />
        </button>
      </div>
      {(report.message || known) && (
        <p class="mt-2 whitespace-pre-wrap break-words">{report.message || (known && t(known[0]))}</p>
      )}
      {known && (
        <p class="mt-2 text-sm">
          <a
            href={`https://wiki.elegoo.com/en/centauri-carbon-2-combo/errorcode-${known[1]}`}
            target="_blank"
            rel="noopener noreferrer"
            class="text-cyan underline"
          >
            {t('printer.report_wiki')}
          </a>
        </p>
      )}
      <p class="mt-2 text-xs text-muted">
        {tpl('printer.report_last', { seconds: report.age })} {t('printer.report_history')}
      </p>
      {(!ok || !data.connected) && <p class="text-xs text-muted">{t('printer.report_disconnected')}</p>}
    </section>
  )
}
