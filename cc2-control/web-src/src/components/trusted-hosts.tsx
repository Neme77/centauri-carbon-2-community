import { useEffect, useState } from 'preact/hooks'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { PasswordInput } from '@/components/ui/field'
import { errText, notify, request } from '@/lib/api'
import { ask } from '@/lib/confirm'
import { t } from '@/lib/i18n'
import { lanRequest, useLanCode } from '@/lib/lan-code'

const path = '/api/trusted-hosts'
const validName = (host: string) => {
  const labels = host.split('.')
  return (
    host.length <= 249 &&
    labels.every(label => /^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$/.test(label)) &&
    !/^(?:localhost|[0-9]+|0x[0-9a-f]*)$/.test(labels[labels.length - 1])
  )
}

function HostEditor() {
  const [previous, setPrevious] = useState<string[] | null>(null)
  const [text, setText] = useState('')
  const [error, setError] = useState('')
  const [busy, setBusy] = useState(false)
  const [code, setCode, clear] = useLanCode()

  useEffect(() => {
    const controller = new AbortController()
    request(path, { signal: controller.signal })
      .then(data => {
        if (controller.signal.aborted) return
        if (
          !Array.isArray(data?.hosts) ||
          !data.hosts.every((name: unknown) => typeof name === 'string' && validName(name))
        ) {
          setError(t('canvas.unavailable'))
          return
        }
        setPrevious(data.hosts)
        setText(data.hosts.join('\n'))
      })
      .catch(e => {
        if (!controller.signal.aborted) setError(errText(e))
      })
    return () => controller.abort()
  }, [])

  const hosts = text
    .split('\n')
    .map(line => line.trim().replace(/[A-Z]/g, c => c.toLowerCase()))
    .filter(Boolean)
  const valid = hosts.length <= 8 && hosts.every(validName) && new Set(hosts).size === hosts.length
  const canSave = previous && !busy && valid && code.trim() && hosts.join('\n') !== previous.join('\n')
  const save = async () => {
    if (!canSave) return
    setBusy(true)
    try {
      if (
        !(await ask(
          hosts.length ? `${t('settings.host_confirm')}\n${hosts.join('\n')}` : t('settings.host_clear'),
          true
        ))
      )
        return
      setError('')
      const result = await lanRequest(path, code, {
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ previous, hosts }),
      })
      setText(result.hosts.join('\n'))
      setPrevious(result.hosts)
      notify(t('settings.host_saved'))
    } catch (e) {
      setError(errText(e))
    } finally {
      clear()
      setBusy(false)
    }
  }

  return (
    <div class="mt-3 grid gap-2">
      {previous ? (
        <>
          <label htmlFor="trusted-host-list">{t('settings.host_hint')}</label>
          <textarea
            id="trusted-host-list"
            class="w-full rounded-md border border-edge bg-field p-2 text-sm"
            rows={3}
            spellcheck={false}
            autoCapitalize="none"
            autoComplete="off"
            value={text}
            onInput={e => setText(e.currentTarget.value)}
            aria-invalid={!valid}
            aria-describedby="trusted-host-note"
            disabled={busy}
          />
          {!valid && (
            <p class="text-amber" role="alert">
              {t('settings.host_invalid')}
            </p>
          )}
          <p id="trusted-host-note" class="text-sm text-muted">
            {t('settings.host_trust')}
          </p>
          <div class="flex flex-wrap items-center gap-2">
            <label htmlFor="trusted-host-code">{t('settings.lan_access_code')}</label>
            <PasswordInput
              id="trusted-host-code"
              autoComplete="off"
              value={code}
              onInput={e => setCode(e.currentTarget.value)}
              disabled={busy}
            />
            <Button disabled={!canSave} onClick={save}>
              {t('settings.host_save')}
            </Button>
          </div>
        </>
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

export function TrustedHosts() {
  const [open, setOpen] = useState(false)
  return (
    <Card>
      <details onToggle={e => setOpen(e.currentTarget.open)}>
        <summary class="cursor-pointer font-semibold">{t('settings.host_title')}</summary>
        {open && <HostEditor />}
      </details>
    </Card>
  )
}
