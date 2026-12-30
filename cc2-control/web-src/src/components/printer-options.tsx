import { useRef, useState } from 'preact/hooks'
import { AutoLight } from '@/components/auto-light'
import { Card, CardHead } from '@/components/ui/card'
import { Switch } from '@/components/ui/field'
import { errText, notify } from '@/lib/api'
import { adaptiveLeveling, setAdaptiveLeveling, t, tpl } from '@/lib/i18n'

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

export const PrinterOptions = () => (
  <Card class="mt-3.5" data-printer-options>
    <CardHead icon="settings" title="settings.printer_options" />
    <AdaptiveLeveling />
    <AutoLight />
  </Card>
)
