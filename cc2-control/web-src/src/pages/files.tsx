import { deleteRetrying } from '@/lib/delete-retry'
import { useEffect, useRef, useState } from 'preact/hooks'
import { ask } from '@/lib/confirm'
import {
  ArrowUp,
  Check,
  ChevronRight,
  Download,
  FileText,
  Folder,
  HardDrive,
  Play,
  RefreshCw,
  Search,
  Trash2,
  Upload as UploadIcon,
  Usb,
} from 'lucide-preact'
import { cn } from '@/lib/utils'
import { Card, CardHead, Page } from '@/components/ui/card'
import { Button } from '@/components/ui/button'
import { Input, Select } from '@/components/ui/field'
import { Pagination, PAGE_SIZE, pageIndex } from '@/components/pagination'
import { Row } from '@/components/shared'
import { errText, notify, request } from '@/lib/api'
import { t, tpl } from '@/lib/i18n'
import { duration, fileSize } from '@/lib/format'
import { compareFileDates, fileModified } from '@/lib/file-date'
import { startFileOfSize } from '@/pages/print-dialog'
import { QueuedChip } from '@/components/queue-next'
import { FilePicture } from '@/components/file-picture'
import { type FileCut, type FileEntry as Entry, fileTag, listFiles } from '@/lib/files'
import { useFilePicture } from '@/lib/pictures'
import { Tag } from '@/components/ui/badge'
import { tooLargeForPrinter } from '@/lib/printer-file-limit'

const key = (e: { storage: string; path?: string; file?: any }) => `${e.storage}\n${e.path ?? e.file.path}`
// Let the browser stream/save the attachment; never buffer a large G-code in a Blob.
const download = (entry: Entry) => {
  const link = document.createElement('a')
  link.href = `/api/gcode-files/download?storage=${entry.storage}&file=${encodeURIComponent(entry.file.path)}`
  link.download = entry.file.path.split('/').pop() || 'download.gcode'
  document.body.append(link)
  link.click()
  link.remove()
}
const where = (s: string) => t(s === 'usb' ? 'files.usb_drive' : 'files.internal_memory')
const storageOptions = [
  { id: 'internal', icon: HardDrive },
  { id: 'usb', icon: Usb },
] as const
type Storage = Entry['storage']
type FileLocation = { storage: Storage; folder: string }
const parentFolder = (path: string) => path.slice(0, Math.max(0, path.lastIndexOf('/')))
const destinationPath = ({ storage, folder }: FileLocation) =>
  folder ? `${where(storage)} / ${folder.split('/').join(' / ')}` : `${where(storage)} /`
const I = { size: 16, strokeWidth: 1 }
const metaCache = new Map<string, any>()
const body = (s: string, p: string) => ({
  method: 'POST',
  headers: { 'Content-Type': 'text/plain;charset=UTF-8', 'X-CC2-Request': '1' },
  body: `${s}\n${p}`,
  cache: 'no-store' as const,
})
const deletionReasons = {
  file_delete_fresh_status: 'files.delete_reason_fresh_status',
  file_delete_busy: 'files.delete_reason_busy',
  file_delete_upload_busy: 'files.delete_reason_upload_busy',
  file_delete_pending_print: 'files.delete_reason_pending_print',
  file_delete_active_print_unknown: 'files.delete_reason_active_print_unknown',
  file_delete_active_print: 'files.delete_reason_active_print',
  file_delete_state_unknown: 'files.delete_reason_state_unknown',
  file_delete_storage_unavailable: 'files.delete_reason_storage_unavailable',
  file_delete_unsafe_file: 'files.delete_reason_unsafe_file',
  file_delete_failed: 'files.delete_reason_failed',
} as const
const failure = (r: Response, deletion = false) =>
  r
    .json()
    .then(j => {
      if (!deletion) return String(j.error || `HTTP ${r.status}`)
      const key = Object.keys(deletionReasons).includes(j?.code)
        ? deletionReasons[j.code as keyof typeof deletionReasons]
        : null
      return t(key || 'files.delete_reason_failed')
    })
    .catch(() => (deletion ? t('files.delete_reason_failed') : `HTTP ${r.status}`))

export const Files = () => {
  const [space, setSpace] = useState<{ internal: any; usb: any }>({ internal: null, usb: null })
  const [page, setPage] = useState(0)
  const [entries, setEntries] = useState<Entry[]>([])
  const [location, setLocation] = useState<FileLocation>({ storage: 'internal', folder: '' })
  const { storage, folder } = location
  const [q, setQ] = useState(''),
    [sort, setSort] = useState('newest')
  const [checked, setChecked] = useState<Set<string>>(new Set())
  const [sel, setSel] = useState<Entry | null>(null)
  const [busy, setBusy] = useState(false),
    [loaded, setLoaded] = useState(false)
  const [loadError, setLoadError] = useState<string | null>(null)
  const listing = useRef<AbortController | null>(null)
  const folderPath = useRef<HTMLElement>(null)
  const focusFolder = useRef(false)
  // Warn only when traversal guards (or an older backend) leave a partial list.
  const [cut, setCut] = useState<FileCut[]>([])

  const refresh = async (announce = false) => {
    listing.current?.abort()
    const controller = new AbortController()
    listing.current = controller
    try {
      const { entries: next, cut: partial, space: free } = await listFiles(controller.signal)
      if (controller.signal.aborted) return
      setSpace(free)
      setEntries(next)
      setCut(partial)
      setLocation(current => {
        let folder = current.folder
        while (folder && !next.some(e => e.storage === current.storage && e.file.path.startsWith(`${folder}/`))) {
          folder = parentFolder(folder)
        }
        return folder === current.folder ? current : { ...current, folder }
      })
      const available = new Set(next.map(key))
      setChecked(current => new Set([...current].filter(k => available.has(k))))
      setSel(current => (current ? next.find(e => key(e) === key(current)) || null : null))
      setLoaded(true)
      setLoadError(null)
      if (announce) notify(t('files.protected_file_list_refreshed'))
    } catch (e) {
      if (controller.signal.aborted) return
      const error = errText(e)
      setLoadError(error)
      notify(tpl('files.file_list_unavailable_error', { error }), 'error')
    }
  }
  useEffect(() => {
    refresh()
    return () => listing.current?.abort()
  }, [])

  useEffect(() => setPage(0), [q, storage, folder, sort])
  useEffect(() => {
    if (!focusFolder.current) return
    focusFolder.current = false
    folderPath.current?.focus()
  }, [folder])

  const navigate = (nextStorage: Storage, nextFolder = '') => {
    if (storage === nextStorage && folder === nextFolder) return
    focusFolder.current = storage === nextStorage
    setLocation({ storage: nextStorage, folder: nextFolder })
    setQ('')
    setPage(0)
    setSel(null)
    setChecked(new Set())
  }
  const segments = folder ? folder.split('/') : []
  const query = q.trim().toLowerCase()
  const inStorage = entries.filter(e => e.storage === storage)
  // The API lists G-code paths. Project their next segment as folders and keep the original file for actions.
  const prefix = folder ? `${folder}/` : ''
  const folders = new Set<string>()
  const files: { kind: 'file'; entry: Entry; name: string }[] = []
  for (const entry of inStorage) {
    if (!entry.file.path.startsWith(prefix)) continue
    const name = entry.file.path.slice(prefix.length)
    if (query) {
      if (!name.toLowerCase().includes(query)) continue
    } else if (name.includes('/')) {
      folders.add(name.split('/')[0])
      continue
    }
    files.push({ kind: 'file', entry, name })
  }
  files.sort((a, b) =>
    sort === 'name'
      ? a.name.localeCompare(b.name)
      : sort === 'size'
        ? Number(b.entry.file.size || 0) - Number(a.entry.file.size || 0)
        : compareFileDates(a.entry.file, b.entry.file)
  )
  const rows = [
    ...[...folders].sort((a, b) => a.localeCompare(b)).map(name => ({ kind: 'folder' as const, name })),
    ...files,
  ]
  const currentPage = pageIndex(page, rows.length)
  useEffect(() => setPage(currentPage), [currentPage])
  const visible = rows.slice(currentPage * PAGE_SIZE, (currentPage + 1) * PAGE_SIZE)
  const visibleFiles = visible.flatMap(row => (row.kind === 'file' ? [row.entry] : []))
  const toggle = (k: string, on: boolean) =>
    setChecked(s => {
      const n = new Set(s)
      on ? n.add(k) : n.delete(k)
      return n
    })
  const items = () =>
    [...checked]
      .map(k => {
        const i = k.indexOf('\n')
        return { storage: k.slice(0, i), path: k.slice(i + 1) }
      })
      .filter(i => i.storage && i.path)

  const guard = () => {
    if (busy) {
      notify(t('files.finish_the_current_file_operation'), 'error')
      return true
    }
    return false
  }
  const remove = async (e: Entry) => {
    const { storage } = e,
      path = e.file.path
    if (
      guard() ||
      !(await ask(`${tpl('files.permanently_delete_this_g_code', { where: where(storage) })}\n\n${path}`, true))
    )
      return
    try {
      const r = await deleteRetrying(fetch, '/api/gcode-files/delete', body(storage, path))
      if (!r.ok) throw Error(await failure(r, true))
      setSel(current => (current && key(current) === key(e) ? null : current))
      notify(tpl('files.deleted_path_from_where', { path, where: where(storage) }))
      await refresh()
    } catch (err) {
      notify(
        tpl('files.delete_failed_error', {
          error: err instanceof TypeError ? t('files.delete_reason_failed') : errText(err),
        }),
        'error'
      )
    }
  }
  const bulk = async (kind: 'delete' | 'copy') => {
    const list = items()
    if (!list.length) return
    let dest = ''
    if (kind === 'delete') {
      if (!(await ask(tpl('files.permanently_delete_n_selected_g', { n: list.length }), true))) return
    } else {
      const d = new Set(list.map(i => (i.storage === 'usb' ? 'internal' : 'usb')))
      if (d.size !== 1) return notify(t('files.select_files_from_only_one_storage'), 'error')
      dest = [...d][0]
      if (!(await ask(tpl('files.copy_n_selected_files_to_where', { n: list.length, where: where(dest) })))) return
    }
    let done = 0
    for (const i of list) {
      try {
        const r =
          kind === 'delete'
            ? await deleteRetrying(fetch, '/api/gcode-files/delete', body(i.storage, i.path))
            : await fetch('/api/gcode-files/copy', body(i.storage, `${dest}\n${i.path}`))
        if (!r.ok) throw Error(await failure(r, kind === 'delete'))
        if (kind === 'delete') toggle(key(i), false)
        done++
      } catch (err) {
        notify(
          tpl('files.stopped_after_n_files_error', {
            n: done,
            error: kind === 'delete' && err instanceof TypeError ? t('files.delete_reason_failed') : errText(err),
          }),
          'error'
        )
        break
      }
    }
    await refresh()
    if (done === list.length)
      notify(tpl(kind === 'delete' ? 'files.deleted_n_selected_files' : 'files.copied_n_selected_files', { n: done }))
  }

  const cols =
    'grid grid-cols-[minmax(0,1fr)_auto] items-center gap-2 border-b border-edge px-3 py-2 cc2-md:col-span-full cc2-md:grid-cols-subgrid'
  return (
    <Page title="common.files" sub="files.browse_protected_g_code_storage_on">
      <fieldset class="mb-3.5 grid min-w-0 grid-cols-2 gap-3.5">
        <legend class="sr-only">{t('files.storage')}</legend>
        {storageOptions.map(({ id, icon: Icon }) => {
          const selected = storage === id
          return (
            <Button
              key={id}
              variant={selected ? 'active' : 'default'}
              aria-pressed={selected}
              class="min-w-0 items-start justify-start p-3 text-left"
              onClick={() => navigate(id)}
            >
              <span class="grid w-full min-w-0 grid-cols-[auto_minmax(0,1fr)_auto] items-start gap-x-2 gap-y-1">
                <Icon {...I} class="mt-0.5" />
                <span class="font-semibold text-fg [overflow-wrap:anywhere]">{where(id)}</span>
                <Check {...I} class={cn('mt-0.5', !selected && 'invisible')} />
                <span class="col-span-full text-xs text-muted">
                  {space[id]
                    ? tpl('files.space_available', {
                        available: fileSize(space[id].available_bytes),
                        total: fileSize(space[id].total_bytes),
                      })
                    : t(loaded || loadError ? 'files.space_unavailable' : 'files.loading_files')}
                </span>
              </span>
            </Button>
          )
        })}
      </fieldset>
      <div class="grid grid-cols-[minmax(0,1fr)] items-start gap-3.5 cc2-xl:grid-cols-[minmax(0,2.5fr)_minmax(330px,.95fr)]">
        <Card>
          <CardHead title="files.file_browser" />
          <nav
            ref={folderPath}
            tabIndex={-1}
            aria-label={t('files.folder_path')}
            class="mb-2 flex min-w-0 flex-wrap items-center gap-1.5 rounded-md border border-edge bg-bg p-1.5"
          >
            <Button
              variant="ghost"
              class="px-2"
              title={t('files.up_one_folder')}
              aria-label={t('files.up_one_folder')}
              disabled={!folder}
              onClick={() => navigate(storage, parentFolder(folder))}
            >
              <ArrowUp {...I} />
            </Button>
            {[where(storage), ...segments].map((name, index) => {
              const path = segments.slice(0, index).join('/')
              return (
                <span key={path} class="flex min-w-0 max-w-full items-center gap-1.5">
                  {index > 0 && <ChevronRight {...I} class="shrink-0 text-muted" />}
                  {index === segments.length ? (
                    <span aria-current="location" class="px-2 font-semibold [overflow-wrap:anywhere]">
                      {name}
                    </span>
                  ) : (
                    <Button
                      variant="ghost"
                      class="min-w-0 px-2 text-left [overflow-wrap:anywhere]"
                      onClick={() => navigate(storage, path)}
                    >
                      {name}
                    </Button>
                  )}
                </span>
              )
            })}
          </nav>
          <div class="grid grid-cols-[minmax(0,1fr)_auto] gap-2 cc2-md:grid-cols-[minmax(0,1fr)_minmax(0,.55fr)_auto]">
            <div class="relative col-span-2 cc2-md:col-span-1">
              <Search {...I} class="pointer-events-none absolute left-2.5 top-1/2 -translate-y-1/2 text-muted" />
              <Input
                class="pl-8"
                aria-label={t('files.search_files')}
                placeholder={t('files.search_files')}
                value={q}
                onInput={e => setQ(e.currentTarget.value)}
              />
            </div>
            <Select aria-label={t('files.sort')} value={sort} onChange={e => setSort(e.currentTarget.value)}>
              <option value="newest">{t('files.newest_first')}</option>
              <option value="name">{t('common.name')}</option>
              <option value="size">{t('files.size')}</option>
            </Select>
            <Button onClick={() => refresh(true)} aria-label={t('files.refresh')}>
              <RefreshCw {...I} />
            </Button>
          </div>
          {inStorage.some(e => fileModified(e.file.modified) === null) && (
            <p class="cc2-file-date-note mt-3 text-sm text-muted">{t('files.date_unavailable_hint')}</p>
          )}
          {checked.size > 0 && (
            <div class="my-3 flex flex-wrap items-center gap-2">
              <strong>{tpl('files.n_selected', { n: checked.size })}</strong>
              <Button onClick={() => bulk('copy')}>{t('files.copy_selected')}</Button>
              <Button variant="danger" onClick={() => bulk('delete')}>
                {t('files.delete_selected')}
              </Button>
            </div>
          )}
          <div class="mt-3.5 overflow-hidden rounded-lg border border-edge cc2-md:grid cc2-md:grid-cols-[minmax(0,2fr)_minmax(0,.55fr)_minmax(0,.85fr)_auto] cc2-md:gap-x-2">
            <div class={cn(cols, 'min-h-11 text-muted')}>
              <span>
                <input
                  type="checkbox"
                  title={t('files.select_all_shown_files')}
                  aria-label={t('files.select_all_shown_files')}
                  disabled={!visibleFiles.length}
                  checked={visibleFiles.length > 0 && visibleFiles.every(e => checked.has(key(e)))}
                  onChange={e => {
                    for (const x of visibleFiles) toggle(key(x), e.currentTarget.checked)
                  }}
                />{' '}
                {t('common.name')}
              </span>
              <span class="hidden cc2-md:inline">{t('files.size')}</span>
              <span class="hidden cc2-md:inline">{t('files.modified')}</span>
              <span>{t('files.actions')}</span>
            </div>
            {visible.map(row => {
              if (row.kind === 'folder')
                return (
                  <Button
                    key={`folder:${row.name}`}
                    variant="ghost"
                    class="col-span-full min-h-12 w-full justify-start rounded-none border-b-edge px-3 text-left"
                    onClick={() => navigate(storage, prefix + row.name)}
                  >
                    <Folder size={20} strokeWidth={1.5} class="shrink-0 text-cyan" />
                    <span class="min-w-0 flex-1 font-semibold [overflow-wrap:anywhere]">{row.name}</span>
                    <ChevronRight {...I} class="shrink-0 text-muted" />
                  </Button>
                )
              const e = row.entry
              return (
                // biome-ignore lint/a11y/noStaticElementInteractions lint/a11y/useKeyWithClickEvents: whole-row click is a mouse shortcut; keyboard users select through the file name button
                <div
                  key={key(e)}
                  onClick={() => setSel(e)}
                  class={cn(
                    cols,
                    'cc2-file-row min-h-16 cursor-pointer',
                    sel && key(sel) === key(e) && 'bg-field outline outline-1 -outline-offset-1 outline-cyan'
                  )}
                >
                  {/* A narrow window gives the picture and the name the first line and the actions the last. */}
                  <div class="cc2-file-identity col-span-2 flex min-w-0 items-center gap-2.5 font-semibold cc2-md:col-span-1">
                    <input
                      type="checkbox"
                      title={t('files.select_file')}
                      aria-label={t('files.select_file')}
                      checked={checked.has(key(e))}
                      onClick={ev => ev.stopPropagation()}
                      onChange={ev => toggle(key(e), ev.currentTarget.checked)}
                    />
                    <FilePicture storage={e.storage} path={e.file.path} tag={fileTag(e.file)} row />
                    {/* The tags (queue, not printable) sit under the name, so the name keeps the width of the column. */}
                    <div class="grid min-w-0 flex-1 justify-items-start gap-1">
                      <button
                        type="button"
                        class="cc2-file-name max-w-full min-w-0 text-left font-semibold [overflow-wrap:anywhere] hover:underline"
                        title={e.file.path}
                        onClick={() => setSel(e)}
                        aria-pressed={sel !== null && key(sel) === key(e)}
                      >
                        {row.name}
                      </button>
                      <span class="cc2-file-chips flex flex-wrap items-center gap-1.5">
                        <QueuedChip storage={e.storage} path={e.file.path} />
                        {tooLargeForPrinter(e.file.size) && (
                          <Tag class="border-red text-red" title={t('files.not_printable_2gib')} data-not-printable>
                            {t('files.not_printable')}
                          </Tag>
                        )}
                      </span>
                    </div>
                  </div>
                  <span class="hidden cc2-md:inline">{fileSize(e.file.size)}</span>
                  <span class="hidden cc2-md:inline">
                    {fileModified(e.file.modified) !== null
                      ? new Date(Number(e.file.modified) * 1000).toLocaleString()
                      : t('files.date_unavailable')}
                  </span>
                  <div class="order-last col-span-2 flex justify-self-end gap-1.5 cc2-md:order-none cc2-md:col-span-1 cc2-md:justify-self-auto">
                    <Button
                      class="px-2.5"
                      title={t('files.download_g_code')}
                      aria-label={t('files.download_g_code')}
                      onClick={ev => {
                        ev.stopPropagation()
                        download(e)
                      }}
                    >
                      <Download {...I} />
                    </Button>
                    <Button
                      class="px-2.5"
                      onClick={ev => {
                        ev.stopPropagation()
                        startFileOfSize(e.storage, e.file.path, e.file.size)
                      }}
                    >
                      <Play {...I} />
                      {t('files.print')}
                    </Button>
                    <Button
                      class="hidden px-2.5 cc2-sm:inline-flex"
                      variant="danger"
                      onClick={ev => {
                        ev.stopPropagation()
                        remove(e)
                      }}
                    >
                      {t('common.delete')}
                    </Button>
                  </div>
                  {sel && key(sel) === key(e) && <div class="cc2-file-expanded col-span-2 hidden">{e.file.path}</div>}
                </div>
              )
            })}
            {!visible.length && (
              <p class="col-span-full p-4 text-muted" role="status">
                {!loaded && loadError
                  ? tpl('files.file_list_unavailable_error', { error: loadError })
                  : t(
                      !loaded
                        ? 'files.loading_files'
                        : query
                          ? 'files.no_matching_g_code_files'
                          : 'files.no_g_code_in_folder'
                    )}
              </p>
            )}
          </div>
          <Pagination page={currentPage} total={rows.length} onChange={setPage} />
          {cut
            .filter(c => c.storage === storage)
            .map(c => (
              <p key={c.storage} class="mt-2.5 text-muted">
                {tpl('files.showing_newest_n_of_total', { where: where(c.storage), n: c.n, total: c.total })}
              </p>
            ))}
        </Card>
        <div class="grid min-w-0 gap-3.5">
          <Detail entry={sel} onPrint={e => startFileOfSize(e.storage, e.file.path, e.file.size)} onDelete={remove} />
          <Upload location={location} busy={busy} setBusy={setBusy} refresh={refresh} />
        </div>
      </div>
    </Page>
  )
}

const Detail = ({
  entry,
  onPrint,
  onDelete,
}: {
  entry: Entry | null
  onPrint: (e: Entry) => void
  onDelete: (e: Entry) => void
}) => {
  const [meta, setMeta] = useState<any>(null)
  const k = entry ? `${key(entry)}\n${Number(entry.file.size || 0)}\n${Number(entry.file.modified || 0)}` : ''
  // The same picture as in the file's row: one request serves both.
  const thumb = useFilePicture(entry?.storage || '', entry?.file.path || '', entry ? fileTag(entry.file) : '')
  useEffect(() => {
    setMeta(null)
    if (!entry) return
    let dead = false
    const { storage, file } = entry
    ;(async () => {
      try {
        let m = metaCache.get(k)
        if (!m) {
          m = await request('/api/gcode-files/metadata', body(storage, file.path))
          metaCache.set(k, m)
        }
        if (!dead) setMeta(m)
      } catch {
        /* details stay empty */
      }
    })()
    return () => {
      dead = true
    }
  }, [k])
  if (!entry)
    return (
      <Card aria-label={t('files.file_details')}>
        <CardHead title="files.file_details" />
        <p class="text-muted">{t('files.select_a_g_code_file_to')}</p>
      </Card>
    )
  const ok = (v: any) => v !== null && v !== undefined && Number.isFinite(Number(v)) && Number(v) >= 0
  const temp = (v: any, max: number) => (ok(v) && Number(v) <= max ? `${Math.round(Number(v))} °C` : '—')
  return (
    <Card class="flex flex-col" aria-label={t('files.file_details')}>
      <CardHead title="files.file_details" />
      <div class="flex min-w-0 items-center gap-2">
        <FileText size={28} strokeWidth={1} class="shrink-0 text-muted" />
        <div class="min-w-0">
          <h3 class="text-base font-semibold leading-snug [overflow-wrap:anywhere]">{entry.file.path}</h3>
          <small class="text-xs text-muted">{where(entry.storage)}</small>
        </div>
      </div>
      <div class="my-4 grid min-h-56 place-items-center overflow-hidden rounded-lg border border-edge">
        {thumb ? (
          <img src={thumb} alt={t('files.g_code_model_preview')} class="max-h-72 w-full object-contain p-2.5" />
        ) : (
          <FileText size={56} strokeWidth={1} class="text-edge" />
        )}
      </div>
      <div>
        <Row label="files.size" value={fileSize(entry.file.size)} />
        {tooLargeForPrinter(entry.file.size) && (
          <div class="my-2 text-xs text-red" data-not-printable>
            {t('files.not_printable_2gib')}
          </div>
        )}
        <Row
          label="files.layers"
          value={meta && ok(meta.layers) && Number(meta.layers) > 0 ? Math.round(Number(meta.layers)) : '—'}
        />
        <Row
          label="files.estimated_print_time"
          value={meta && ok(meta.estimated_seconds) ? duration(meta.estimated_seconds) : '—'}
        />
        <Row
          label="files.filament_est"
          value={meta && ok(meta.filament_grams) ? `${Number(meta.filament_grams).toFixed(1)} g` : '—'}
        />
        <Row label="files.nozzle_temperature" value={meta ? temp(meta.nozzle_temperature, 500) : '—'} />
        <Row label="files.bed_temperature" value={meta ? temp(meta.bed_temperature, 200) : '—'} />
      </div>
      <Button wide variant="primary" class="mt-4" onClick={() => onPrint(entry)}>
        <Play {...I} />
        {t('files.start_protected_print')}
      </Button>
      <Button wide class="mt-2" onClick={() => download(entry)}>
        <Download {...I} />
        {t('files.download_g_code')}
      </Button>
      <Button wide variant="danger" class="mt-2" onClick={() => onDelete(entry)}>
        <Trash2 {...I} />
        {t('common.delete')}
      </Button>
      <p class="mt-3 text-center text-muted">{t('files.confirmation_is_required_for')}</p>
    </Card>
  )
}

const Upload = ({
  location,
  busy,
  setBusy,
  refresh,
}: {
  location: FileLocation
  busy: boolean
  setBusy: (b: boolean) => void
  refresh: () => Promise<void>
}) => {
  const pick = useRef<HTMLInputElement>(null)
  const [uploadingTo, setUploadingTo] = useState<FileLocation | null>(null)
  const [pct, setPct] = useState(-1),
    [over, setOver] = useState(false),
    [note, setNote] = useState<string | null>(null), // null = the default hint, translated at render time
    [picked, setPicked] = useState('')
  const go = async () => {
    const file = pick.current?.files?.[0]
    const { storage, folder } = location
    const destination = destinationPath(location)
    if (busy || !file) return notify(t('files.choose_a_g_code_file_first'), 'error')
    if (
      !file.name ||
      new TextEncoder().encode(file.name).length >= 256 ||
      !/\.gcode$/i.test(file.name) ||
      file.size === 0 ||
      file.size > 512 * 1024 * 1024
    )
      return notify(t('files.choose_a_valid_gcode_file_between'), 'error')
    if (
      !(await ask(
        `${tpl('files.upload_name_size_to_where', { name: file.name, size: fileSize(file.size), where: destination })}\n\n${t('files.the_file_will_not_be_printed')}`
      ))
    )
      return
    setBusy(true)
    setUploadingTo(location)
    setPct(0)
    setNote(tpl('files.uploading_n', { n: 0 }))
    try {
      await new Promise<void>((resolve, reject) => {
        const x = new XMLHttpRequest()
        const target = folder ? `&folder=${encodeURIComponent(folder)}` : ''
        x.open('POST', `/api/gcode-files/upload?storage=${storage}${target}&name=${encodeURIComponent(file.name)}`)
        x.setRequestHeader('Content-Type', 'application/octet-stream')
        x.setRequestHeader('X-CC2-Request', '1')
        x.timeout = 1830000
        x.upload.onprogress = ev => {
          if (ev.lengthComputable) {
            const p = Math.min(100, Math.round((ev.loaded * 100) / ev.total))
            setPct(p)
            setNote(tpl('files.uploading_n', { n: p }))
          }
        }
        x.onerror = () => reject(Error(t('files.network_error')))
        x.ontimeout = () => reject(Error(t('files.upload_timed_out')))
        x.onload = () => {
          if (x.status === 201) resolve()
          else {
            let m = `HTTP ${x.status}`
            try {
              const { code, error } = JSON.parse(x.responseText)
              m =
                code === 'file_upload_folder_unavailable'
                  ? t('files.upload_folder_unavailable')
                  : code === 'file_upload_invalid_path'
                    ? t('files.upload_invalid_path')
                    : error || m
            } catch {
              /* keep HTTP status */
            }
            reject(Error(m))
          }
        }
        x.send(file)
      })
      if (pick.current) pick.current.value = ''
      setPicked('')
      setPct(100)
      const completed = tpl('files.name_uploaded_to_where', { name: file.name, where: destination })
      setNote(completed)
      notify(completed)
      await refresh()
    } catch (e) {
      const m = tpl('files.upload_failed_error', { error: errText(e) })
      setNote(m)
      notify(m, 'error')
    } finally {
      setUploadingTo(null)
      setBusy(false)
    }
  }
  return (
    <Card>
      <CardHead title="files.upload_file" end={t('files.local_upload')} />
      {/* biome-ignore lint/a11y/noStaticElementInteractions: drag and drop is a pointer shortcut; the file input and button are the keyboard path */}
      <div
        class={cn(
          'grid grid-cols-[minmax(0,1fr)] justify-items-center gap-2.5 rounded-lg border border-dashed border-cyan p-3 transition-colors',
          over && 'bg-cyan/10'
        )}
        onDragOver={e => {
          if (busy) return
          e.preventDefault()
          setOver(true)
        }}
        onDragLeave={() => setOver(false)}
        onDrop={e => {
          e.preventDefault()
          setOver(false)
          const f = e.dataTransfer?.files
          if (busy || !f?.length || !pick.current) return
          pick.current.files = f
          setPicked(f[0].name)
          void go()
        }}
      >
        <input
          ref={pick}
          type="file"
          accept=".gcode"
          class="hidden"
          disabled={busy}
          aria-label={t('files.select_g_code_file')}
          onChange={e => setPicked(e.currentTarget.files?.[0]?.name ?? '')}
        />
        <div class="flex w-full min-w-0 flex-wrap items-center gap-x-3 gap-y-1">
          <Button disabled={busy} onClick={() => pick.current?.click()}>
            <FileText {...I} />
            {t('files.select_g_code_file')}
          </Button>
          <span class="max-w-full truncate text-muted">{picked || t('files.no_file_selected')}</span>
        </div>
        <div class="w-full min-w-0 rounded-md border border-edge bg-field p-2">
          <span class="block text-xs text-muted">{t('files.destination')}</span>
          <strong class="block [overflow-wrap:anywhere]">{destinationPath(uploadingTo ?? location)}</strong>
        </div>
        <Button variant="primary" disabled={busy} onClick={go}>
          <UploadIcon {...I} />
          {t('files.upload_g_code')}
        </Button>
        <small class="text-muted">{t('files.or_drop_a_gcode_file_here')}</small>
        {pct >= 0 && <progress class="w-full" aria-label={t('files.upload_g_code')} value={pct} max="100" />}
        <small class="text-center text-muted">{note ?? t('files.maximum_upload_size_no_automatic')}</small>
      </div>
    </Card>
  )
}
