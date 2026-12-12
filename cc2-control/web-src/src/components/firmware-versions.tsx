import { Fragment } from 'preact'
import { useEffect, useState } from 'preact/hooks'
import { request } from '@/lib/api'
import { t } from '@/lib/i18n'

// The firmware the printer runs, as its own display shows it: GET /api/firmware/versions serves the display's
// /opt/inst/firmware_version/versions.json unchanged (src/firmware_versions.h). Its fields are not named here, so a
// firmware that adds or renames one still shows every entry: nested objects become dotted names, arrays numbered ones.
export type FirmwareVersions = { community_firmware?: string; printer?: Record<string, unknown> | null }

const MAX_ROWS = 40

export function flattenVersions(value: unknown, prefix = '', rows: [string, string][] = []): [string, string][] {
  if (rows.length >= MAX_ROWS) return rows
  if (value !== null && typeof value === 'object') {
    for (const [key, item] of Object.entries(value as Record<string, unknown>)) {
      flattenVersions(item, prefix ? `${prefix}.${key}` : key, rows)
      if (rows.length >= MAX_ROWS) break
    }
  } else if (prefix) {
    rows.push([prefix, value === null ? '—' : String(value)])
  }
  return rows
}

export function FirmwareVersionRows() {
  const [data, setData] = useState<FirmwareVersions | null>(null)
  const [failed, setFailed] = useState(false)
  useEffect(() => {
    request('/api/firmware/versions')
      .then(setData)
      .catch(() => setFailed(true))
  }, [])
  const rows = data?.printer ? flattenVersions(data.printer) : []
  return (
    <>
      <span>{t('settings.community_firmware')}</span>
      <b data-testid="community-firmware">{data?.community_firmware || '—'}</b>
      <span class="self-start">{t('settings.printer_firmware')}</span>
      {rows.length ? (
        <dl
          data-testid="printer-firmware"
          class="m-0 grid min-w-0 grid-cols-[minmax(0,1fr)_minmax(0,1fr)] gap-x-3 gap-y-1"
        >
          {rows.map(([name, value]) => (
            <Fragment key={name}>
              <dt class="min-w-0 font-mono break-all text-muted">{name}</dt>
              <dd class="m-0 min-w-0 font-semibold break-all tabular-nums">{value}</dd>
            </Fragment>
          ))}
        </dl>
      ) : (
        <span data-testid="printer-firmware" class="text-muted">
          {data || failed ? t('settings.printer_firmware_unavailable') : '…'}
        </span>
      )}
    </>
  )
}
