import { store, ls } from './store'
import { request } from './api'
import { syncPrinterClock } from './clock'
import { duration, finishTime } from './format'
import { subState } from './machine'
import { cornerHeights } from './screws'

export type Page =
  | 'dashboard'
  | 'control'
  | 'job'
  | 'files'
  | 'queue'
  | 'history'
  | 'bed'
  | 'calibrations'
  | 'canvas'
  | 'spools'
  | 'pandabreath'
  | 'console'
  | 'appearance'
  | 'settings'
const PAGES: Page[] = [
  'dashboard',
  'control',
  'job',
  'files',
  'queue',
  'history',
  'bed',
  'calibrations',
  'canvas',
  'spools',
  'pandabreath',
  'console',
  'appearance',
  'settings',
]

// Routes live in the URL hash (#files, #bed/plates, #bed/align, #calibrations/nozzle): the backend only serves /, so no server change is needed.
// #camera is the separate camera window opened from the camera card; it is not a menu page.
export type BedTab = 'mesh' | 'plates' | 'align' | 'tilt'
export type SettingsTab = 'connection' | 'integrations' | 'appearance' | 'about' | 'updates' | 'backup'
export type AppearanceTab = 'overview' | 'themes' | 'layout' | 'widgets' | 'profiles' | 'transfer' | 'advanced'
const SETTINGS_TABS: SettingsTab[] = ['connection', 'integrations', 'appearance', 'about', 'updates', 'backup']
const APPEARANCE_TABS: AppearanceTab[] = ['overview', 'themes', 'layout', 'widgets', 'profiles', 'transfer', 'advanced']
const route = () => {
  const [path, sub] = location.hash.slice(1).split('/')
  // Old bookmarks select the moved tool without starting a calibration.
  const p = path === 'bed' && (sub === 'nozzle' || sub === 'cell') ? 'calibrations' : path
  return {
    calibration: p === 'calibrations' && (sub === 'nozzle' || sub === 'advanced' || sub === 'cell') ? sub : 'tools',
    page: (PAGES.includes(p as Page) ? p : 'dashboard') as Page,
    // #bed/screws and #bed/align, the two tabs this one replaced, both lead to Bed alignment.
    bed: (p === 'bed' && (sub === 'screws' || sub === 'align')
      ? 'align'
      : p === 'bed' && (sub === 'plates' || sub === 'tilt')
        ? sub
        : 'mesh') as BedTab,
    settings: (p === 'settings' && SETTINGS_TABS.includes(sub as SettingsTab) ? sub : 'connection') as SettingsTab,
    appearance: (p === 'appearance' && APPEARANCE_TABS.includes(sub as AppearanceTab)
      ? sub
      : 'overview') as AppearanceTab,
    camera: p === 'camera',
  }
}
export const nav = store(route())
addEventListener('hashchange', () => {
  nav.set(route())
  window.scrollTo(0, 0)
  document.querySelector('main')?.focus({ preventScroll: true }) // announces the new page to screen readers
})
export const openPage = (page: Page, bed: BedTab = 'mesh') => {
  const hash = `#${page}${page === 'bed' && bed !== 'mesh' ? `/${bed}` : ''}`
  if (location.hash === hash) nav.set(route())
  else location.hash = hash
}

export const openCalibration = (tab: string) => {
  location.hash = tab === 'tools' ? '#calibrations' : `#calibrations/${tab}`
}

export const openSettings = (tab: SettingsTab = 'connection') => {
  const hash = `#settings/${tab}`
  if (location.hash === hash) nav.set(route())
  else location.hash = hash
}

export const openAppearance = (tab: AppearanceTab = 'overview') => {
  const hash = `#appearance/${tab}`
  if (location.hash === hash) nav.set(route())
  else location.hash = hash
}

// Side menu: collapsed to icons only; the choice is remembered per browser.
export const mobileMenu = store({ open: false })
export const menu = store({ collapsed: ls.get('cc2-menu') === 'collapsed' })
export const toggleMenu = () => {
  const collapsed = !menu.get().collapsed
  ls.set('cc2-menu', collapsed ? 'collapsed' : 'open')
  menu.set({ collapsed })
}

// `at`: performance.now() when the request behind `data` was sent, so a reply predating a change can be told apart.
export const printer = store({ data: null as any, rev: 0, ok: true, at: 0, headReadAt: 0 })
export const health = store({ data: null as any, setup: null as any })
export const consoleLog = store({ text: null as string | null }) // null: nothing received yet, the page shows its own placeholder
export const screwText = store({ text: '', minGeneration: 0 })
export const consoleStatus = store({
  busy: false,
  completed: false,
  success: false,
  generation: 0,
  command: '',
  // A screw measurement is sent line by line and can be cancelled between two lines (screws:cancel).
  cancellable: false,
  cancelling: false,
  cancelled: false,
  // The job ended because the printer reported an error (not a cancel and not a lost connection): the program says so in the
  // output of the job (console.c staged_run).
  printerError: false,
})
export const screwSession = store({
  heights: {} as Record<string, number>,
  appliedGeneration: 0,
  minGeneration: 0,
})

export const thermalTimes = { nozzle: [] as number[], bed: [] as number[], chamber: [] as number[] }
export const thermalHistory = { nozzle: [] as number[], bed: [] as number[], chamber: [] as number[] }

let printerRequestSettledAt = 0

export async function refreshPrinter(checkHeadSensor = false) {
  const sent = performance.now()
  try {
    const headers: Record<string, string> = checkHeadSensor ? { 'X-CC2-Head-Sensor': '1' } : { 'X-CC2-Motion': '1' }
    const data = await request('/api/printer', { headers })
    if (sent < printerRequestSettledAt) return
    printerRequestSettledAt = sent
    for (const [key, v] of [
      ['nozzle', data.extruder?.temperature],
      ['bed', data.heater_bed?.temperature],
      ['chamber', data.chamber?.temperature],
    ] as const) {
      if (v !== null && v !== undefined && Number.isFinite(Number(v))) {
        const a = thermalHistory[key]
        a.push(Number(v))
        const times = thermalTimes[key]
        times.push(Date.now())
        while (times.length && times[0] < Date.now() - 300_000) {
          times.shift()
          a.shift()
        }
      }
    }
    zoffset.set({
      v: typeof data.z_offset?.value === 'number' ? data.z_offset.value : null,
      pending: Boolean(data.z_offset?.pending),
      timedOut: Boolean(data.z_offset?.timed_out),
      reference: typeof data.z_offset?.reference === 'number' ? data.z_offset.reference : null,
    })
    printer.set(s => ({
      data,
      rev: s.rev + 1,
      ok: true,
      at: sent,
      headReadAt: typeof data.head_filament === 'boolean' ? Date.now() : s.headReadAt,
    }))
  } catch {
    if (sent < printerRequestSettledAt) return
    printerRequestSettledAt = sent
    zoffset.set({ v: null })
    printer.set({ ok: false })
  } // keep the last data, flag the link as down
}

export async function refreshHealth() {
  try {
    const data = await request('/api/health')
    health.set({ data })
    syncPrinterClock(data)
  } catch {
    /* offline */
  }
}

// Only Settings > Connection shows the LAN-code state, so only that page polls it.
export async function refreshSetup() {
  try {
    health.set({ setup: await request('/api/setup') })
  } catch {
    /* offline */
  }
}

// The console output last received, named by the instance of CC2 Control, the generation and the stored length it
// reports for it. Sent back as ?since=<generation>:<length>:<instance>, so a poll of an unchanged console costs a few
// bytes instead of the whole output. The generation and the length start again with every start of CC2 Control, so only
// the same instance can vouch that the same two numbers mean the same text: a different or missing instance is answered
// in full. The start value asks "is it still empty and untouched?" without an instance, which is answered in full
// as well, and an older CC2 Control ignores the parameter and answers in full every time.
type ConsoleSeen = { generation: number; length: number; output: string; instance: string }
const consoleStart: ConsoleSeen = { generation: 0, length: 0, output: '', instance: '' }
let consoleSeen = consoleStart
// The instance the last reply named. Kept when the cache is dropped (a failed request): CC2 Control restarting while the
// connection is down is told by the next reply as well.
let consoleInstance = ''

// CC2 Control restarted: what was derived from the console output of the earlier instance (the screw result and the
// heights of a session) belongs to a console that is gone, and its generation counter starts again.
const forgetDerivedConsole = () => {
  screwText.set({ text: '', minGeneration: 0 })
  screwSession.set({ heights: {}, appliedGeneration: 0, minGeneration: 0 })
}

export async function refreshConsole() {
  const seen = consoleSeen
  try {
    const status = await request(
      `/api/console?since=${seen.generation}:${seen.length}${seen.instance ? `:${seen.instance}` : ''}`
    )
    const instance = /^[0-9a-f]{16}$/.test(String(status.instance)) ? String(status.instance) : ''
    if (instance) {
      if (consoleInstance && instance !== consoleInstance) forgetDerivedConsole()
      consoleInstance = instance
    }
    // "unchanged": the output is left out because it still is the text this request named. Only the instance that was
    // asked about can say so; any other answer of that kind cannot be shown and is not used (the next one is complete).
    const unchanged = status.unchanged === true
    if (unchanged && (!seen.instance || instance !== seen.instance)) {
      consoleSeen = consoleStart
      return
    }
    const out = unchanged ? seen.output : String(status.output || '')
    if (!unchanged) {
      const length = Number(status.output_len)
      consoleSeen =
        Number.isInteger(length) && length >= 0 && instance
          ? { generation: Number(status.generation) || 0, length, output: out, instance }
          : consoleStart
    }
    const command = String(status.command || '')
    const generation = Number(status.generation) || 0
    consoleStatus.set({
      busy: Boolean(status.busy),
      completed: Boolean(status.completed),
      success: Boolean(status.success),
      generation,
      command,
      cancellable: Boolean(status.cancellable),
      cancelling: Boolean(status.cancelling),
      cancelled: Boolean(status.cancelled),
      printerError:
        Boolean(status.completed) &&
        !status.success &&
        !status.cancelled &&
        out.includes('the printer reported an error'),
    })
    const measured = command.includes('SAVE_GCODE_STATE NAME=CC2_SCREW_MEASURE')
    const tram = command.includes('SAVE_GCODE_STATE NAME=CC2_SCREW_TRAM')
    // Only a screw measurement replaces the shown result: another job of the console (the steps of a mesh calibration,
    // a command typed in the console) leaves the last evaluation standing. A new measurement clears it when it is sent.
    if (measured && generation >= screwText.get().minGeneration) {
      screwText.set({ text: status.completed && status.success ? out : '' })
    }
    if (
      tram &&
      status.completed &&
      status.success &&
      generation >= screwSession.get().minGeneration &&
      generation > screwSession.get().appliedGeneration
    ) {
      const next = cornerHeights(out)
      const prev = { ...screwSession.get().heights }
      screwSession.set({
        heights: { ...prev, ...next },
        appliedGeneration: generation,
        minGeneration: screwSession.get().minGeneration,
      })
    }
    if ((out || null) !== consoleLog.get().text) {
      consoleLog.set({ text: out || null })
    }
  } catch {
    consoleSeen = consoleStart // offline or restarting: the next answer comes in full
  }
}

// Derived, display-ready view of the /api/printer payload.
export function view(d: any) {
  const stopping = d?.machine?.sub_status === 2503 || d?.machine?.status_name === 'Stopping'
  const state: string = stopping ? 'Stopping' : d?.machine?.status_name || 'Unknown'
  const jobState = String(d?.print?.state || '')
  const paused = !stopping && (/pause/i.test(jobState) || /pause/i.test(state))
  const rawFilename: string = d?.print?.filename || ''
  const layer = d?.print?.current_layer || 0
  const totalRaw = d?.print && (d.print.total_layer || d.print.total_layers || d.print.total_layer_count)
  const total: number | string = Number(totalRaw) > 0 ? Number(totalRaw) : '—'
  const active =
    Boolean(d?.print?.filename) && (/print|pause/i.test(state) || /print|pause/i.test(String(d?.print?.state || '')))
  const elapsed = Number(d?.print?.duration),
    remaining = Number(d?.print?.remaining)
  const homed = String(d?.motion?.homed_axes || '')
  return {
    state,
    detail: stopping ? '' : subState(d?.machine),
    rawFilename,
    layer,
    total,
    active,
    homed,
    // An idle printer may retain the last job’s 100% until the next home.
    // Keep that native value in the payload; the current-job display has no active progress.
    progress:
      /idle|ready/i.test(state) && !/print|pause/i.test(jobState)
        ? 0
        : Math.max(0, Math.min(100, Number(d?.machine?.progress || 0))),
    idle: /idle|ready/i.test(state),
    printing: !stopping && !paused && (/print/i.test(state) || /print/i.test(jobState)),
    paused,
    elapsedText: active ? duration(elapsed) : '—',
    remainingText: active ? duration(remaining) : '—',
    finishText: active ? finishTime(remaining) : '—',
    projected:
      active && Number.isFinite(elapsed) && Number.isFinite(remaining)
        ? elapsed + remaining
        : Number(d?.print?.total_duration),
    lightOn: Number(d?.hardware?.light) === 1,
    // X/Y chopper mode requested through CC2 Control; null after a printer restart (the configured mode returns).
    motorMode: (d?.motor_mode === 'quiet' || d?.motor_mode === 'normal' ? d.motor_mode : null) as
      | 'quiet'
      | 'normal'
      | null,
    pos: (a: 'x' | 'y' | 'z') => `${Number(d?.motion?.[a] || 0).toFixed(2)} mm`,
    fan: (k: 'part' | 'aux' | 'box') => Math.max(0, Math.min(100, Math.round((Number(d?.fans?.[k] || 0) / 255) * 100))),
  }
}

export const presetDefaults = [
  { name: 'PLA', nozzle: 200, bed: 60, min: 190, max: 230 },
  { name: 'PETG', nozzle: 240, bed: 70, min: 220, max: 260 },
  { name: 'ABS', nozzle: 250, bed: 100, min: 230, max: 280 },
  { name: 'ASA', nozzle: 255, bed: 100, min: 240, max: 280 },
  { name: 'TPU', nozzle: 220, bed: 50, min: 200, max: 240 },
  { name: 'PA-CF', nozzle: 285, bed: 100, min: 260, max: 300 },
]
export const presets = store({ list: presetDefaults.map(p => ({ ...p })) as any[] })
export async function loadPresets() {
  try {
    const l = await request('/api/material-presets')
    if (Array.isArray(l) && l.length) presets.set({ list: l })
  } catch {
    /* defaults */
  }
}
export const savePresets = (list: any[]) =>
  request('/api/material-presets', {
    method: 'PUT',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(list),
  })

// Camera and Moonraker live on other ports of the same host.
const CAMERA_URL_KEY = 'cc2-camera-url'
const defaultCameraUrl = () => (location.protocol === 'http:' ? `http://${location.hostname}:8080/` : '/camera/')

function parseCameraUrl(value: string): URL | null {
  try {
    const relative = value.startsWith('/')
    if (!relative && !/^https?:\/\//i.test(value)) return null
    const url = relative ? new URL(value, location.href) : new URL(value)
    if (relative && url.origin !== location.origin) return null
    if (url.username || url.password || url.hash) return null
    if (url.protocol !== 'https:' && (url.protocol !== 'http:' || location.protocol === 'https:')) return null
    return url
  } catch {
    return null
  }
}

export const cameraUrlSetting = {
  get: () => ls.get(CAMERA_URL_KEY) ?? '',
  valid: (value: string) => !value.trim() || Boolean(parseCameraUrl(value.trim())),
  save: (value: string) => {
    const trimmed = value.trim()
    if (!trimmed) ls.del(CAMERA_URL_KEY)
    else if (parseCameraUrl(trimmed)) ls.set(CAMERA_URL_KEY, trimmed)
  },
}

function buildCameraUrl(endpoint: string, q: string) {
  const url = parseCameraUrl(endpoint) ?? new URL(defaultCameraUrl(), location.href)
  for (const [key, value] of new URLSearchParams(q)) url.searchParams.set(key, value)
  return url.href
}

export const camera = (q = '') => buildCameraUrl(cameraUrlSetting.get(), q)

// Authoritative volatile printer offset; unavailable readback is never shown as zero.
export const zoffset = store({
  v: null as number | null,
  reference: null as number | null,
  pending: false,
  timedOut: false,
})
