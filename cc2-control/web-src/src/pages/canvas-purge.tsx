import { useEffect, useRef, useState } from 'preact/hooks'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Input, Switch } from '@/components/ui/field'
import { post, request } from '@/lib/api'
import { t, tpl } from '@/lib/i18n'
import { poll } from '@/lib/poll'

type Snapshot = {
  editable: boolean
  pending: boolean
  conflict: boolean
  revision: string
  base: number[]
  saved: number[]
  expected: number[]
}
const endpoint = '/api/canvas/purge'
const fields = [
  ['canvas.purge_i', 0, 255],
  ['canvas.purge_k', 10, 300],
] as const

export const CanvasPurge = ({ idle }: { idle: boolean }) => {
  const [open, setOpen] = useState(false)
  const [state, setState] = useState<Snapshot | null>(null)
  const [draft, setDraft] = useState<(string | null)[]>([])
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState(false)
  const writing = useRef(false)
  const sequence = useRef(0)

  const show = (next: Snapshot) => {
    const data = next?.revision ? next : null
    setState(data)
    setDraft(data?.saved.map(v => (v < 0 ? null : String(v))) ?? [])
    setError(false)
  }
  const load = async () => {
    if (writing.current) return
    const seq = ++sequence.current
    setBusy(true)
    try {
      const next = await request(endpoint)
      if (sequence.current === seq) show(next)
    } catch {
      setError(true)
    } finally {
      if (sequence.current === seq) setBusy(false)
    }
  }
  // An external SAVE_CONFIG can replace pending keys. Never overwrite an
  // unsaved draft during a refresh. A stale revision cannot be submitted.
  useEffect(() => {
    if (!open || !state?.pending || state.conflict || busy || error) return
    return poll(async () => {
      const seq = sequence.current
      const next = await request(endpoint)
      if (seq === sequence.current && state.revision !== next.revision) setError(true)
    }, 5000)
  }, [open, state, busy, error])

  const locked = !idle || !state?.editable || busy || error
  const actions = draft.map((value, i) => {
    const n = value === null ? -1 : Number(value)
    if (value !== null && (!/^(0|[1-9]\d{0,2})$/.test(value) || n < fields[i][1] || n > fields[i][2])) return ''
    if (n === state?.saved[i] && n === state?.expected[i]) return 'keep'
    return value ?? 'default'
  })
  const canSave = !locked && actions.length === 2 && !actions.includes('') && actions.some(a => a !== 'keep')
  const save = async () => {
    if (!canSave || !state || writing.current) return
    writing.current = true
    ++sequence.current
    setBusy(true)
    try {
      show(await post(endpoint, [state.revision, ...actions].join(':')))
    } catch {
      setError(true)
    } finally {
      setBusy(false)
      writing.current = false
    }
  }

  return (
    <Card class="mt-3.5" data-canvas-purge>
      <details
        onToggle={e => {
          setOpen(e.currentTarget.open)
          if (e.currentTarget.open) void load()
        }}
      >
        <summary class="cursor-pointer font-semibold text-cyan">{t('canvas.purge_title')}</summary>
        <p class="my-3 text-sm text-muted">{t('canvas.purge_hint')}</p>
        {state && (
          <fieldset class="grid min-w-0 gap-4 sm:grid-cols-2" disabled={locked}>
            {fields.map(([name, min, max], i) => {
              const enabled = draft[i] !== null
              const edit = (value: string | null) => setDraft(old => old.map((v, k) => (i === k ? value : v)))
              return (
                <div key={name} class="min-w-0 rounded-lg border border-edge p-3">
                  <div class="flex items-center justify-between gap-2">
                    <label class="font-medium" for={name}>
                      {t(name)}
                    </label>
                    <Switch
                      label={tpl('canvas.purge_custom', { name: t(name) })}
                      on={enabled}
                      onClick={() => edit(enabled ? null : String(state.saved[i] < 0 ? state.base[i] : state.saved[i]))}
                    />
                  </div>
                  <div class="mt-2 flex flex-wrap items-center justify-between gap-2">
                    <span class="text-sm text-muted">
                      {tpl('canvas.purge_base', { value: state.base[i] })}
                      {state.saved[i] >= 0 && (
                        <span class="block">{tpl('canvas.purge_saved', { value: state.saved[i] })}</span>
                      )}
                    </span>
                    <Input
                      id={name}
                      class="w-24"
                      type="number"
                      min={min}
                      max={max}
                      step={1}
                      required
                      value={draft[i] ?? state.base[i]}
                      disabled={!enabled || locked}
                      aria-invalid={actions[i] === ''}
                      onInput={e => edit(e.currentTarget.value)}
                    />
                  </div>
                </div>
              )
            })}
          </fieldset>
        )}
        <div class="mt-3 flex flex-wrap items-center gap-2">
          <Button onClick={save} disabled={!canSave}>
            {t('canvas.unload_save')}
          </Button>
          <Button onClick={load} disabled={busy}>
            {t('network.refresh')}
          </Button>
          {error ? (
            <span role="alert">{t('canvas.purge_refresh')}</span>
          ) : !state?.editable && !busy ? (
            <span role="alert">{t('canvas.purge_locked')}</span>
          ) : state?.conflict ? (
            <span role="alert">
              {tpl('canvas.purge_conflict', {
                i: state.expected[0] < 0 ? '—' : state.expected[0],
                k: state.expected[1] < 0 ? '—' : state.expected[1],
              })}
            </span>
          ) : state?.pending ? (
            <span role="status">{t('canvas.purge_pending')}</span>
          ) : null}
        </div>
      </details>
    </Card>
  )
}
