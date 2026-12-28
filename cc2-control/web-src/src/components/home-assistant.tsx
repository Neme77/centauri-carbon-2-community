import { useEffect, useRef, useState } from 'preact/hooks'
import { Button } from '@/components/ui/button'
import { Input, PasswordInput, Select } from '@/components/ui/field'
import { errText, notify, request } from '@/lib/api'
import { type Key, t } from '@/lib/i18n'
import { lanRequest, useLanCode } from '@/lib/lan-code'

const path = '/api/ha-mqtt'
type Profile = { enabled: boolean; tls: boolean; ip: string; status: string }
const labels: Record<string, Key> = {
  off: 'control.off',
  online: 'common.connected',
  connecting: 'common.connecting',
  waiting: 'settings.waiting',
  retry: 'ha.retry',
  clock: 'ha.clock',
  stopping: 'settings.waiting',
  profile: 'ha.profile',
}

export function HomeAssistant() {
  const [data, setData] = useState<Profile | null>(null)
  const [tls, setTls] = useState(true)
  const [ip, setIp] = useState('')
  const [code, setCode, clear] = useLanCode()
  const [busy, setBusy] = useState(false)
  const [failed, setFailed] = useState(false)
  const [refresh, setRefresh] = useState(0)
  const pending = useRef(false)
  useEffect(() => {
    if (busy) return
    let alive = true
    let timer = 0
    const read = async () => {
      try {
        const profile: Profile = await request(path)
        if (!alive || pending.current) return
        setFailed(false)
        setData(profile)
        if (!data || profile.enabled) {
          setTls(profile.tls)
          setIp(profile.ip)
        }
        // One status read on entry. Disabled installations have no timer.
        if (profile.enabled || profile.status === 'stopping')
          timer = window.setTimeout(read, profile.status === 'stopping' ? 1000 : 5000)
      } catch {
        if (alive && !pending.current) setFailed(true)
      }
    }
    void read()
    return () => {
      alive = false
      clearTimeout(timer)
    }
  }, [busy, refresh])
  const change = async () => {
    if (!data || pending.current) return
    const body = data.enabled ? { enabled: false } : { enabled: true, tls, ip: tls ? '' : ip.trim() }
    pending.current = true
    setBusy(true)
    try {
      setData(await lanRequest(path, code, { body: JSON.stringify(body) }))
    } catch (error) {
      notify(errText(error), 'error')
    } finally {
      clear()
      pending.current = false
      setBusy(false)
    }
  }
  return (
    <details class="my-2 border-y border-edge py-3">
      <summary class="cursor-pointer">
        <b>Home Assistant · MQTT Discovery</b>
        <span class="ml-2 text-muted" role="status">
          {failed
            ? t('canvas.unavailable')
            : data
              ? labels[data.status]
                ? t(labels[data.status])
                : `${t('appearance.token_red')} · MQTT ${data.status.toUpperCase()}`
              : t('history.loading')}
        </span>
      </summary>
      <p class="my-2 text-muted">{t('ha.share')}</p>
      {failed ? (
        <Button onClick={() => setRefresh(refresh + 1)}>{t('common.camera_retry_now')}</Button>
      ) : data ? (
        <fieldset disabled={busy || data.status === 'stopping' || data.status === 'storage'} class="grid min-w-0 gap-2">
          <div class="grid items-end gap-2 cc2-md:grid-cols-2">
            <label htmlFor="ha-transport">
              MQTT
              <Select
                id="ha-transport"
                value={tls ? 'tls' : 'lan'}
                disabled={data.enabled}
                onChange={e => setTls(e.currentTarget.value === 'tls')}
              >
                <option value="tls">TLS · broker.json + ca.pem</option>
                <option value="lan">{t('ha.open')}</option>
              </Select>
            </label>
            {!tls && (
              <label htmlFor="ha-broker">
                {t('network.ip')} · MQTT 1883
                <Input
                  id="ha-broker"
                  value={ip}
                  placeholder="192.168.1.20"
                  maxLength={15}
                  disabled={data.enabled}
                  onInput={e => setIp(e.currentTarget.value)}
                />
              </label>
            )}
          </div>
          {tls && !data.enabled && <p class="text-muted">{t('ha.profile')} · /opt/usr/cc2-home-assistant/</p>}
          <div class="flex flex-wrap items-end gap-2">
            <label htmlFor="ha-lan">
              {t('settings.lan_access_code')}
              <PasswordInput
                id="ha-lan"
                value={code}
                autoComplete="off"
                onInput={e => setCode(e.currentTarget.value)}
              />
            </label>
            <Button disabled={!code.trim() || (!data.enabled && !tls && !ip.trim())} onClick={change}>
              {t(data.enabled ? 'experiments.disable' : 'experiments.enable')}
            </Button>
          </div>
        </fieldset>
      ) : null}
    </details>
  )
}
