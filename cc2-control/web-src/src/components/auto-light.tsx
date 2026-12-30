import { useEffect, useRef, useState } from 'preact/hooks'
import { Button } from '@/components/ui/button'
import { PasswordInput, Select, Switch } from '@/components/ui/field'
import { errText, notify, request } from '@/lib/api'
import { t } from '@/lib/i18n'
import { lanRequest, useLanCode } from '@/lib/lan-code'

const path = '/api/auto-light'
const timers = [0, 5, 10, 30]
type Options = { idle: number; start: boolean; finish: 'keep' | 'off' | 'blink' }

function settings(value: Options): Options {
  if (
    !timers.includes(value?.idle) ||
    typeof value.start !== 'boolean' ||
    !['keep', 'off', 'blink'].includes(value.finish)
  ) {
    throw new Error(t('canvas.unavailable'))
  }
  return { idle: value.idle, start: value.start, finish: value.finish }
}

function LightEditor() {
  const [saved, setSaved] = useState<Options>()
  const [draft, setDraft] = useState<Options>()
  const [code, setCode, clear] = useLanCode()
  const [error, setError] = useState('')
  const [busy, setBusy] = useState(false)
  const lock = useRef(false)
  useEffect(() => {
    const controller = new AbortController()
    request(path, { signal: controller.signal })
      .then(data => {
        if (controller.signal.aborted) return
        const current = settings(data)
        setSaved(current)
        setDraft(current)
      })
      .catch(e => {
        if (!controller.signal.aborted) setError(errText(e))
      })
    return () => controller.abort()
  }, [])

  const changed =
    saved && draft && (draft.start !== saved.start || draft.finish !== saved.finish || draft.idle !== saved.idle)
  const canSave = changed && code.trim() && !busy
  const save = async () => {
    if (!canSave || lock.current) return
    lock.current = true
    setBusy(true)
    setError('')
    try {
      const current = settings(
        await lanRequest(path, code, {
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(draft),
        })
      )
      setSaved(current)
      setDraft(current)
      notify(t('appearance.saved'))
    } catch (e) {
      setError(errText(e))
    } finally {
      clear()
      lock.current = false
      setBusy(false)
    }
  }

  return (
    <div class="mt-3 grid gap-3">
      {draft ? (
        <fieldset class="grid min-w-0 gap-3" disabled={busy}>
          <div class="grid items-end gap-3 cc2-md:grid-cols-2">
            <label class="grid min-w-0 gap-1">
              {t('light.idle')}
              <Select
                aria-label={t('light.idle')}
                value={String(draft.idle)}
                onChange={e => setDraft({ ...draft, idle: Number(e.currentTarget.value) })}
              >
                {timers.map(minutes => (
                  <option key={minutes} value={minutes}>
                    {minutes || t('light.none')}
                  </option>
                ))}
              </Select>
            </label>
            <label class="grid min-w-0 gap-1">
              {t('light.end')}
              <Select
                aria-label={t('light.end')}
                value={draft.finish}
                onChange={e => setDraft({ ...draft, finish: e.currentTarget.value as Options['finish'] })}
              >
                <option value="keep">{t('light.keep')}</option>
                <option value="off">{t('control.off')}</option>
                <option value="blink">{t('light.blink')}</option>
              </Select>
            </label>
          </div>
          <div class="flex items-center justify-between gap-3">
            <span>{t('light.start')}</span>
            <Switch
              label={t('light.start')}
              on={draft.start}
              onClick={() => setDraft({ ...draft, start: !draft.start })}
            />
          </div>
          <p class="text-xs text-muted">{t('light.hint')}</p>
          <div class="flex flex-wrap items-center gap-2">
            <label htmlFor="auto-light-code">{t('settings.lan_access_code')}</label>
            <PasswordInput
              class="w-48"
              aria-label={t('settings.lan_access_code')}
              id="auto-light-code"
              autoComplete="off"
              value={code}
              onInput={e => setCode(e.currentTarget.value)}
            />
            <Button disabled={!canSave} onClick={save}>
              {t('plates.save')}
            </Button>
          </div>
        </fieldset>
      ) : (
        !error && <span role="status">{t('history.loading')}</span>
      )}
      {error && (
        <p role="alert" class="text-amber">
          {error}
        </p>
      )}
    </div>
  )
}

export function AutoLight() {
  const [open, setOpen] = useState(false)
  return (
    <details class="mt-3 border-t border-edge pt-3" data-auto-light onToggle={e => setOpen(e.currentTarget.open)}>
      <summary class="cursor-pointer font-semibold">{t('light.auto')}</summary>
      {open && <LightEditor />}
    </details>
  )
}
