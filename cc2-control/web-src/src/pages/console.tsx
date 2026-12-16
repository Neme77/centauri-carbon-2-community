import { useEffect, useRef, useState } from 'preact/hooks'
import { ask } from '@/lib/confirm'
import { copyText } from '@/lib/clipboard'
import { Activity, Check as CheckIcon, Copy, Send, Trash2, TriangleAlert } from 'lucide-preact'
import { store } from '@/lib/store'
import { cn } from '@/lib/utils'
import { Card, CardHead, Page } from '@/components/ui/card'
import { Button } from '@/components/ui/button'
import { Pip } from '@/components/ui/badge'
import { Input, Switch } from '@/components/ui/field'
import { Icon } from '@/components/icons'
import { errText, notify, post, request } from '@/lib/api'
import { type Key, t, tpl } from '@/lib/i18n'
import { statusTitle } from '@/lib/machine'
import { poll, usePoll } from '@/lib/poll'
import { consoleLog, consoleStatus, printer, refreshConsole, view } from '@/lib/state'

const I = { size: 16, strokeWidth: 1 }
const expert = store({ on: false })
const live = store({ on: false, text: '', dropped: 0, connected: false, error: false })
async function refreshLive() {
  if (!live.get().on) return
  try {
    const data = await post('/api/console/monitor')
    if (!live.get().on) return
    const text = (data.frames as string[])
      .map(frame => {
        try {
          const event = JSON.parse(frame)
          const message = event.params?.response ?? event.params?.message ?? event.report?.message
          return typeof message === 'string' ? message : frame
        } catch {
          return frame
        }
      })
      .join('\n')
    live.set({ text, dropped: data.dropped, connected: data.connected, error: false })
  } catch {
    live.set({ error: true, connected: false })
  }
}
const refreshConsolePage = () => {
  if (!live.get().on) return refreshConsole()
}
const history: string[] = [] // commands sent in this session, for the arrow-key recall

async function submitConsole(command: string, strict: boolean) {
  command = command.trim()
  if (!command) return null
  try {
    const submitted = await post(strict ? '/api/console/command?strict=1' : '/api/console/command', command)
    await refreshConsole()
    return submitted
  } catch (e) {
    const stamp = new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' })
    consoleLog.set(s => ({ text: `${s.text ?? ''}\n[${stamp}]  CC2 Control: command rejected — ${errText(e)}`.trim() }))
    notify(tpl('console.command_rejected_error', { error: errText(e) }), 'error')
    return null
  }
}

export async function sendConsole(command: string) {
  return Boolean(await submitConsole(command, false))
}

type CustomButton = { label: string; gcode: string }
type CustomButtons = { revision: number; buttons: CustomButton[]; preferences_recovered?: boolean }
type ConsoleJob = { generation: number; instance: string }

const customPath = '/api/console/custom-buttons'
const linesOf = (code: string) =>
  code
    .split(/\r\n|\n|\r/)
    .map(line => line.trim())
    .filter(line => line && !line.startsWith(';'))

const byteLength = (value: string) => new TextEncoder().encode(value).length

// Match the exact job. A console command from another tab or a restart must
// never be taken as confirmation that a saved line finished.
function waitForCustomLine(job: ConsoleJob, signal: AbortSignal) {
  return new Promise<boolean>(resolve => {
    const finish = (ok: boolean) => {
      stop()
      clearTimeout(timeout)
      signal.removeEventListener('abort', cancel)
      resolve(ok)
    }
    const cancel = () => finish(false)
    const stop = poll(async () => {
      try {
        const status = await request(`/api/console?since=${job.generation}:0`, { signal })
        if (status.instance !== job.instance || status.generation > job.generation) finish(false)
        else if (status.generation === job.generation && status.completed) finish(Boolean(status.success))
      } catch {
        finish(false)
      }
    }, 1000)
    const timeout = window.setTimeout(cancel, 905_000)
    if (signal.aborted) cancel()
    else signal.addEventListener('abort', cancel, { once: true })
  })
}

const CustomConsoleButtons = ({ unlocked, idle }: { unlocked: boolean; idle: boolean }) => {
  const [data, setData] = useState<CustomButtons>()
  const [draft, setDraft] = useState<CustomButton & { index: number }>()
  const [saving, setSaving] = useState(false)
  const [sending, setSending] = useState(false)
  const [failed, setFailed] = useState(false)
  const run = useRef<AbortController | null>(null)
  const job = consoleStatus.use()
  const load = async () => {
    try {
      setData(await request(customPath))
      setFailed(false)
    } catch {
      setFailed(true)
    }
  }
  useEffect(() => {
    void load()
    return () => run.current?.abort()
  }, [])

  const save = async (buttons: CustomButton[]) => {
    if (!data || saving) return
    setSaving(true)
    try {
      const result = await request(customPath, {
        method: 'PUT',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ revision: data.revision, custom_buttons: buttons }),
      })
      setData(result)
      setDraft(undefined)
    } catch (e) {
      notify(errText(e), 'error')
      if ((e as { status?: number }).status === 409) {
        setDraft(undefined)
        await load()
      }
    } finally {
      setSaving(false)
    }
  }

  const send = async ({ label, gcode }: CustomButton) => {
    if (run.current || !expert.get().on) return
    const active = new AbortController()
    run.current = active
    setSending(true)
    try {
      if (
        !(await ask(tpl('console.custom_confirm', { label }), true, { label: t('console.custom_gcode'), text: gcode }))
      )
        return
      for (const line of linesOf(gcode)) {
        if (active.signal.aborted || !expert.get().on) break
        const submitted = await submitConsole(line, true)
        if (!submitted) break
        // An accepted emergency stop is intentionally untracked. End the sequence here.
        if (!submitted.generation) break
        if (!(await waitForCustomLine(submitted, active.signal))) {
          if (!active.signal.aborted) notify(t('console.custom_stopped'), 'error')
          break
        }
      }
    } finally {
      run.current = null
      setSending(false)
    }
  }

  const canSave =
    Boolean(draft?.label.trim() && linesOf(draft.gcode).length) &&
    byteLength(draft?.label.trim() || '') <= 48 &&
    byteLength(draft?.gcode.trim() || '') <= 511
  return (
    <Card class="cc2-console-custom">
      <CardHead icon="file" title="console.custom" />
      {failed && <Button onClick={load}>{t('console.custom_retry')}</Button>}
      {data && (
        <div class="grid gap-2">
          {data.preferences_recovered && (
            <p role="status" class="text-sm text-amber">
              {t('settings.preferences_recovered')}
            </p>
          )}
          {!unlocked && <small class="text-muted">{t('console.unlock_console_to_send_g_code')}</small>}
          {data.buttons.map((button, index) => (
            <div class="grid gap-1.5 rounded-md border border-edge p-2" key={index}>
              <Button disabled={!unlocked || !idle || job.busy || sending} onClick={() => send(button)}>
                <Send {...I} />
                <span class="break-all">{button.label}</span>
              </Button>
              <div class="flex flex-wrap gap-2">
                <Button disabled={saving || !!draft} onClick={() => setDraft({ ...button, index })}>
                  {t('console.custom_edit')}
                </Button>
                <Button disabled={saving || !!draft} onClick={() => save(data.buttons.filter((_, i) => i !== index))}>
                  {t('console.custom_remove')}
                </Button>
              </div>
            </div>
          ))}
          {draft ? (
            <form
              class="grid gap-3"
              onSubmit={event => {
                event.preventDefault()
                if (!canSave) return
                const buttons = [...data.buttons]
                buttons[draft.index] = { label: draft.label.trim(), gcode: draft.gcode.trim() }
                void save(buttons)
              }}
            >
              <label class="grid gap-1.5">
                {t('console.custom_label')}
                <Input
                  maxLength={48}
                  value={draft.label}
                  onInput={e => setDraft({ ...draft, label: e.currentTarget.value })}
                />
              </label>
              <label class="grid gap-1.5">
                {t('console.custom_gcode')}
                <textarea
                  class="min-h-24 w-full rounded-md border border-edge bg-field px-2.5 py-1.5 font-mono"
                  maxLength={511}
                  spellcheck={false}
                  value={draft.gcode}
                  onInput={e => setDraft({ ...draft, gcode: e.currentTarget.value })}
                />
              </label>
              <div class="flex gap-2">
                <Button variant="primary" type="submit" disabled={!canSave || saving}>
                  {t('console.custom_save')}
                </Button>
                <Button disabled={saving} onClick={() => setDraft(undefined)}>
                  {t('common.cancel')}
                </Button>
              </div>
            </form>
          ) : (
            <Button
              disabled={saving || data.buttons.length >= 8}
              onClick={() => setDraft({ index: data.buttons.length, label: '', gcode: '' })}
            >
              {t('console.custom_add')}
            </Button>
          )}
        </div>
      )}
    </Card>
  )
}

const Check = ({ children }: { children: Key }) => (
  <div class="flex gap-2.5">
    <CheckIcon {...I} class="shrink-0 text-cyan" />
    {t(children)}
  </div>
)

export const Console = () => {
  const { text } = consoleLog.use()
  const monitor = live.use()
  const on = expert.use().on
  const d = printer.use().data,
    v = view(d)
  consoleStatus.use()
  const [filter, setFilter] = useState(''),
    [auto, setAuto] = useState(true),
    [cmd, setCmd] = useState(''),
    recall = useRef(-1)
  const screen = useRef<HTMLPreElement>(null)
  usePoll(refreshConsolePage, 2500)
  usePoll(refreshLive, 2500)
  // The placeholder comes from this UI, everything else is printer output and stays as received.
  const lines = (
      monitor.on ? monitor.text || t('console.monitor_waiting') : (text ?? t('common.protected_console_ready_waiting'))
    ).split(/\r?\n/),
    shown = (filter ? lines.filter(l => l.toLowerCase().includes(filter.toLowerCase())) : lines).join('\n')
  useEffect(() => {
    if (auto && screen.current) screen.current.scrollTop = screen.current.scrollHeight
  }, [shown, auto])

  const toggleExpert = async () => {
    if (on) return expert.set({ on: false })
    if (await ask(t('console.warning_manual_g_code_can_move'), true)) expert.set({ on: true })
  }
  const send = () => {
    const c = cmd.trim()
    if (!c) return
    if (history[history.length - 1] !== c) history.push(c)
    recall.current = -1
    setCmd('')
    sendConsole(c)
  }
  const browse = (e: KeyboardEvent) => {
    if (e.key === 'Enter') return send()
    if ((e.key !== 'ArrowUp' && e.key !== 'ArrowDown') || !history.length) return
    e.preventDefault()
    recall.current = e.key === 'ArrowUp' ? Math.min(recall.current + 1, history.length - 1) : recall.current - 1
    setCmd(recall.current < 0 ? '' : history[history.length - 1 - recall.current])
  }
  const clear = async () => {
    try {
      if (monitor.on) {
        await post('/api/console/monitor/clear')
        live.set({ text: '', dropped: 0 })
        return
      }
      await post('/api/console/clear')
      consoleLog.set({ text: '' })
      await refreshConsole()
    } catch (e) {
      notify(errText(e), 'error')
    }
  }
  return (
    <Page title="common.console" sub="console.monitor_description">
      <div class="grid gap-3.5 cc2-xl:grid-cols-[minmax(0,2.3fr)_minmax(330px,1fr)]">
        <Card>
          <label class="mb-2 flex items-center gap-2">
            <Switch on={monitor.on} label={t('console.monitor_live')} onClick={() => live.set({ on: !monitor.on })} />
            {t('console.monitor_live')}
          </label>
          <p class="mb-3 text-sm text-muted">{t('console.monitor_hint')}</p>
          {monitor.on && (
            <p role="status" class="mb-2 text-sm text-muted">
              {t(
                monitor.error
                  ? 'console.monitor_unreachable'
                  : monitor.connected
                    ? 'console.monitor_connected'
                    : 'console.monitor_disconnected'
              )}
              {' · '}
              {tpl('console.monitor_dropped', { count: monitor.dropped })}
            </p>
          )}
          <div class="mb-3 flex flex-wrap items-center gap-2.5">
            <Input
              class="min-w-48 flex-1"
              placeholder={t('console.filter_output_e_g_error_echo')}
              value={filter}
              onInput={e => setFilter(e.currentTarget.value)}
            />
            <label class="flex items-center gap-2">
              {t('console.auto_scroll')}{' '}
              <Switch on={auto} label={t('console.auto_scroll')} onClick={() => setAuto(!auto)} />
            </label>
            <Button onClick={clear}>
              <Trash2 {...I} />
              {t('console.clear_output')}
            </Button>
            <Button
              onClick={async () => {
                try {
                  await copyText(screen.current?.textContent || '')
                  notify(t('console.console_copied'))
                } catch (e) {
                  notify(errText(e), 'error')
                }
              }}
            >
              <Copy {...I} />
              {t('console.copy_log')}
            </Button>
          </div>
          <pre
            ref={screen}
            class="m-0 h-[26rem] overflow-auto whitespace-pre-wrap rounded-md border border-edge bg-well p-3.5 font-mono text-well-fg text-[13px] leading-7"
          >
            {shown}
          </pre>
          <details class="mt-4" aria-label={t('console.send_g_code_commands_and_view')}>
            <summary class="cursor-pointer font-semibold">{t('console.send_g_code_command')}</summary>
            <label htmlFor="console-command" class="mb-2 mt-4 block font-semibold">
              {t('console.send_g_code_command')}
            </label>
            <div class="flex gap-2.5">
              <Input
                id="console-command"
                class="flex-1"
                disabled={!on}
                placeholder={t(on ? 'console.enter_g_code_command' : 'console.unlock_console_to_send_g_code')}
                value={cmd}
                onInput={e => setCmd(e.currentTarget.value)}
                onKeyDown={browse}
                autoComplete="off"
                spellcheck={false}
              />
              <Button disabled={!on} onClick={send}>
                <Send {...I} />
                {t('console.send')}
              </Button>
            </div>
          </details>
        </Card>
        <div class="grid content-start gap-3.5">
          <Card>
            <CardHead icon="lock" title="console.protected_terminal" />
            <div
              class={cn(
                'flex gap-3 rounded-md border p-3',
                on ? 'border-green bg-green/10 text-green' : 'border-red bg-red/10 text-red'
              )}
            >
              <Icon n={on ? 'unlock' : 'lock'} class="size-7" />
              <div>
                <strong class="block text-[15px]">{t(on ? 'console.unlocked' : 'console.locked')}</strong>
                <small>
                  {t(on ? 'console.console_enabled_for_this_dashboard' : 'console.confirm_the_warning_to_enable')}
                </small>
              </div>
            </div>
            <div class="mt-2 flex gap-3 rounded-md border border-amber bg-amber/10 p-3 text-amber">
              <TriangleAlert size={30} strokeWidth={1} class="shrink-0" />
              <div>
                <strong class="block text-[15px]">{t('console.arbitrary_g_code_can_move_axes')}</strong>
                <small>{t('console.only_send_commands_you_understand')}</small>
              </div>
            </div>
            <div class="mt-3 border-t border-edge pt-3">
              <h3 class="mb-2 text-base font-semibold">{t('console.unlock_expert_mode')}</h3>
              <Button wide variant="primary" onClick={toggleExpert}>
                <Icon n={on ? 'lock' : 'unlock'} />
                <span>{t(on ? 'console.lock_console' : 'console.unlock_console')}</span>
              </Button>
              <small class="mt-2 block text-muted">{t('console.available_only_while_the_printer')}</small>
            </div>
          </Card>
          <Card>
            <CardHead icon="settings" title="console.safety_rules" />
            <div class="grid gap-3.5 text-[13px]">
              {(
                [
                  'console.motion_commands_require_homing',
                  'console.terminal_locks_when_a_print_starts',
                  'console.simple_local_confirmation_no',
                  'console.kinematic_bypass_commands_remain',
                ] as Key[]
              ).map(s => (
                <Check key={s}>{s}</Check>
              ))}
            </div>
          </Card>
          <Card>
            <CardHead icon="file" title="console.safe_commands" end={t('common.available_when_idle')} />
            <div class="grid grid-cols-2 gap-2">
              {(
                [
                  ['M105', 'common.temperatures'],
                  ['M114', 'common.position'],
                  ['STATUS', 'console.printer_status'],
                  ['HELP', 'console.show_help'],
                ] as [string, Key][]
              ).map(([c, l]) => (
                <Button key={c} class="min-h-14 flex-col text-xs" onClick={() => sendConsole(c)}>
                  <b>{c}</b>
                  <small>{t(l)}</small>
                </Button>
              ))}
            </div>
          </Card>
          <CustomConsoleButtons unlocked={on} idle={v.idle} />
        </div>
      </div>
      <div class="mt-3.5 flex justify-between border-t border-edge px-1 pt-3 text-xs text-muted">
        <span class="flex items-center gap-2">
          <Activity {...I} /> CC2 {t('common.connected')} <Pip hollow /> {statusTitle(v.state).text}
        </span>
        <span>
          {t('console.messages_received')} {d?.messages || 0}
        </span>
      </div>
    </Page>
  )
}
