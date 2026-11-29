import assert from 'node:assert/strict'
import { createServer } from 'vite'
import { chromium } from 'playwright'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { readFileSync } from 'node:fs'

// The slot field switch in the Spoolman card: off by default, saved with the card's Save button (slot_sync, slot_key),
// "Synchronize spools" waits for unsaved changes, every status line of the field, a refused key in the page's language,
// no switch for a backend that does not know the field, the switch does not move, and a phone width without overflow.
// Fake data only (no printer, no Spoolman).
const root = fileURLToPath(new URL('..', import.meta.url))
const en = JSON.parse(readFileSync(path.join(root, 'public/locales/en.json'), 'utf8'))
const fill = (key, vars = {}) => en[key].replace(/\{(\w+)\}/g, (_, k) => String(vars[k]))
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser
try {
  await server.listen()
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}) })
  const origin = server.resolvedUrls.local[0]
  const errors = []
  const lib = { slot_sync: false, slot_key: 'cc2_slot', known: true }
  const slot = { result: 'off', http: 0, choice: '' }
  const sync = { result: 'ok' }
  const create = { busy: false, result: 'none', http: 0, added: 0 }
  let createPosts = 0
  const posts = []
  let postAnswer = null
  const context = await browser.newContext({ viewport: { width: 1440, height: 1400 } })
  const page = await context.newPage()
  page.on('pageerror', e => errors.push(e.message))
  await page.route('**/api/spools', async r => {
    const data = await (await r.fetch()).json()
    Object.assign(data, { enabled: true, spoolman_enabled: true, spoolman_url: 'http://192.0.2.5:7912', spoolman_has_auth: false, spoolman_gen: 5, spoolman_stale_links: 0, spoolman_held: [] })
    if (lib.known) Object.assign(data, { spoolman_slot_sync: lib.slot_sync, spoolman_slot_key: lib.slot_key })
    else { delete data.spoolman_slot_sync; delete data.spoolman_slot_key }
    await r.fulfill({ json: data })
  })
  await page.route('**/api/spoolman', r => {
    if (r.request().method() === 'GET')
      return r.fulfill({
        json: {
          enabled: true, configured: true, last_sync: 1790000000, result: sync.result, http: 0, list: {},
          ...(lib.known ? { slot: { enabled: lib.slot_sync, key: lib.slot_key, name: 'CC2', labels: ['CC2 Canvas 1', 'CC2 Canvas 2', 'CC2 Canvas 3', 'CC2 Canvas 4', 'CC2 External'], retired: 0, create: { ...create }, written: 0, cleared: 0, pending: 0, ...slot, result: !lib.slot_sync ? 'off' : slot.result === 'off' ? 'never' : slot.result } } : {}),
        },
      })
    const form = Object.fromEntries(r.request().postData().split('\n').map(l => [l.slice(0, l.indexOf('=')), l.slice(l.indexOf('=') + 1)]))
    posts.push(form)
    if (postAnswer) return r.fulfill(postAnswer)
    if (form.slot_sync !== undefined) lib.slot_sync = form.slot_sync === '1'
    if (form.slot_key !== undefined) lib.slot_key = form.slot_key || 'cc2_slot'
    return r.fulfill({ json: { ok: true } })
  })
  await page.route('**/api/spoolman/slot-field', r => {
    createPosts++
    Object.assign(create, { busy: false, result: 'created', http: 200, added: 5 })
    return r.fulfill({ status: 202, json: { ok: true } })
  })
  const open = async () => {
    await page.goto(origin + '#spools')
    await page.getByRole('heading', { name: /Spoolman/ }).first().waitFor()
  }
  const toggle = page.getByRole('switch', { name: en['spools.sm_slot'], exact: true })
  const keyInput = page.getByRole('textbox', { name: en['spools.sm_slot_key'], exact: true })
  const syncNow = page.getByRole('button', { name: en['spools.sm_sync_now'], exact: true })
  const save = page.locator('[data-spoolman-slot]').locator('xpath=..').getByRole('button', { name: en['spools.save'], exact: true })
  const line = page.locator('[data-spoolman-slot-status]')

  // 1. Off by default: the switch is off, the key shows the default and cannot be typed in, no line.
  await open()
  assert.equal(await toggle.getAttribute('aria-checked'), 'false')
  assert.equal(await keyInput.inputValue(), 'cc2_slot')
  assert.ok(await keyInput.isDisabled())
  assert.equal(await line.count(), 0)
  assert.ok(await syncNow.isEnabled())

  // 2. Switched on and a key typed: the switch does not move, "Synchronize spools" waits for Save.
  const before = await toggle.boundingBox()
  await toggle.click()
  assert.equal(await toggle.getAttribute('aria-checked'), 'true')
  const after = await toggle.boundingBox()
  assert.deepEqual([before.x, before.y], [after.x, after.y])
  assert.ok(await keyInput.isEnabled())
  assert.ok(await syncNow.isDisabled())
  await keyInput.fill('printer_two')
  await save.click()
  await page.waitForFunction(() => document.querySelector('[data-spoolman-slot-status]'))
  const sent = posts.at(-1)
  assert.equal(sent.url, 'http://192.0.2.5:7912')
  assert.equal(sent.slot_sync, '1')
  assert.equal(sent.slot_key, 'printer_two')
  assert.equal(sent.basic_auth, undefined)
  await line.filter({ hasText: en['spools.sm_slot_never'] }).waitFor()
  await page.waitForFunction(() => !document.querySelector('[aria-busy="true"]'))
  assert.ok(await syncNow.isEnabled())

  // 3. Every status line of the field, after a reload (the saved settings come back from the printer).
  const cases = [
    ['ok', {}, fill('spools.sm_slot_ok', { key: 'printer_two' }), null, false],
    ['tracking_off', {}, en['spools.sm_slot_tracking_off'], null, true],
    ['waiting', {}, en['spools.sm_slot_waiting'], null, true],
    ['field_missing', {}, fill('spools.sm_slot_field_missing', { key: 'printer_two' }), en['spools.sm_slot_field_hint'], true],
    ['field_type', {}, fill('spools.sm_slot_field_type', { key: 'printer_two' }), en['spools.sm_slot_field_hint'], true],
    ['choice_missing', { choice: 'External' }, fill('spools.sm_slot_choice_missing', { key: 'printer_two', choice: 'External' }), en['spools.sm_slot_field_hint'], true],
    ['clear_unsupported', { http: 422 }, en['spools.sm_slot_clear_unsupported'], null, true],
    ['refused', { http: 400 }, fill('spools.sm_slot_refused', { http: 400 }), null, true],
    ['failed', { http: 503 }, en['spools.sm_slot_failed'], null, true],
  ]
  for (const [result, extra, text, hint, warn] of cases) {
    Object.assign(slot, { result, http: 0, choice: '', ...extra })
    await page.reload()
    await line.waitFor({ timeout: 8000 })
    const got = (await line.innerText()).replace(/^[✓⚠]\s*/, '').split('\n')
    assert.equal(got[0], text, result)
    assert.equal(got[1], hint ?? undefined, result)
    assert.equal((await line.getAttribute('class')).includes('border-amber'), warn, result)
    assert.equal(await toggle.getAttribute('aria-checked'), 'true')
    assert.equal(await keyInput.inputValue(), 'printer_two')
  }
  // The sync's own line stays the sync's: the field's problem does not turn it amber.
  assert.ok(!(await page.locator('[data-spoolman-status]').getAttribute('class')).includes('border-amber'))

  // 4. A key the printer refuses: told in the page's language, nothing changes.
  postAnswer = { status: 400, json: { ok: false, error: 'Invalid Spoolman field key: 1 to 64 lowercase letters, digits or _', code: 'spoolman_bad_slot_key' } }
  await keyInput.fill('Printer-2')
  await save.click()
  await page.getByText(en['spools.err_bad_slot_key']).first().waitFor()
  assert.equal(lib.slot_key, 'printer_two')
  postAnswer = null

  // 4b. An empty key is saved as the default: nothing is left unsaved, so "Synchronize spools" is available again.
  await page.reload()
  await keyInput.waitFor()
  await keyInput.fill('')
  assert.ok(await syncNow.isDisabled())
  await save.click()
  await page.waitForFunction(() => !document.querySelector('[aria-busy="true"]'))
  assert.equal(posts.at(-1).slot_key, '')
  assert.equal(lib.slot_key, 'cc2_slot')
  await page.waitForFunction(() => [...document.querySelectorAll('button')].some(b => b.textContent.trim() && !b.disabled && b.getAttribute('aria-busy') === 'false'))
  assert.ok(await syncNow.isEnabled())

  // 4c. The sync itself could not read Spoolman: no "up to date" line for the field (nothing was compared); a problem
  // of the field is still shown.
  Object.assign(slot, { result: 'ok', http: 0, choice: '' })
  sync.result = 'unreachable'
  await page.reload()
  await page.locator('[data-spoolman-status]').filter({ hasText: en['spools.sm_unreachable'] }).waitFor()
  assert.equal(await line.count(), 0)
  Object.assign(slot, { result: 'field_missing' })
  await page.reload()
  await line.filter({ hasText: fill('spools.sm_slot_field_missing', { key: 'cc2_slot' }) }).waitFor()
  sync.result = 'ok'
  slot.result = 'ok'
  await keyInput.fill('printer_two')
  await save.click()
  await page.waitForFunction(() => !document.querySelector('[aria-busy="true"]'))

  // 4d. The labels this printer writes, the warning while a new key is typed, and Create field in Spoolman.
  const createButton = page.getByRole('button', { name: en['spools.sm_slot_create'], exact: true })
  const createLine = page.locator('[data-spoolman-create-status]')
  await page.reload()
  await page.locator('[data-spoolman-slot-labels]').filter({ hasText: fill('spools.sm_slot_labels', { first: 'CC2 Canvas 1', last: 'CC2 External' }) }).waitFor()
  assert.equal(await page.locator('[data-spoolman-slot-key-moved]').count(), 0)
  await keyInput.fill('printer_three')
  await page.locator('[data-spoolman-slot-key-moved]').filter({ hasText: en['spools.sm_slot_key_moved'] }).waitFor()
  assert.ok(await createButton.isDisabled())                // unsaved changes: Save first
  await keyInput.fill('printer_two')
  assert.equal(await page.locator('[data-spoolman-slot-key-moved]').count(), 0)
  assert.ok(await createButton.isEnabled())
  await createButton.click()
  await createLine.filter({ hasText: fill('spools.sm_slot_create_created', { key: 'printer_two' }) }).waitFor()
  assert.equal(createPosts, 1)
  for (const [result, extra, key] of [
    ['updated', { added: 3 }, 'spools.sm_slot_create_updated'],
    ['already', {}, 'spools.sm_slot_create_already'],
    ['field_type', {}, 'spools.sm_slot_create_field_type'],
    ['refused', { http: 400 }, 'spools.sm_slot_create_refused'],
    ['failed', {}, 'spools.sm_slot_create_failed'],
  ]) {
    Object.assign(create, { busy: false, result, http: 0, added: 0, ...extra })
    await page.reload()
    await createLine.filter({ hasText: fill(key, { key: 'printer_two', n: extra.added ?? 0, http: extra.http ?? 0 }) }).waitFor()
    assert.equal((await createLine.getAttribute('class')).includes('border-amber'), !['updated', 'already'].includes(result), result)
  }
  Object.assign(create, { busy: true, result: 'none' })
  await page.reload()
  await createLine.filter({ hasText: en['spools.sm_slot_create_busy'] }).waitFor()
  assert.ok(await createButton.isDisabled())
  Object.assign(create, { busy: false, result: 'none' })

  // 5. Switched off again: saved as off, the line goes.
  await page.reload()
  await toggle.waitFor()
  await toggle.click()
  await save.click()
  await page.waitForFunction(() => !document.querySelector('[data-spoolman-slot-status]'))
  assert.equal(posts.at(-1).slot_sync, '0')
  assert.equal(lib.slot_sync, false)

  // 6. An older backend that does not report the field: no switch, and Save sends no slot settings.
  lib.known = false
  await page.reload()
  await page.getByRole('heading', { name: /Spoolman/ }).first().waitFor()
  assert.equal(await page.locator('[data-spoolman-slot]').count(), 0)
  await page.getByRole('button', { name: en['spools.save'], exact: true }).first().click()
  await new Promise(done => setTimeout(done, 300))
  assert.equal(posts.at(-1).slot_sync, undefined)
  assert.equal(posts.at(-1).slot_key, undefined)
  lib.known = true

  // 7. A phone: no horizontal scroll, the switch and the key field fit.
  await page.setViewportSize({ width: 390, height: 1200 })
  Object.assign(slot, { result: 'choice_missing', choice: 'External' })
  lib.slot_sync = true
  await page.reload()
  await line.waitFor()
  const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth)
  assert.ok(overflow <= 0, `overflow ${overflow}`)
  const box = await page.locator('[data-spoolman-slot]').boundingBox()
  assert.ok(box.x >= 0 && box.x + box.width <= 390)
  assert.deepEqual(errors, [])
  console.log('PASS: Spoolman slot field switch: off by default, saved with Save, sync waits for unsaved changes, every status line, refused key, older backend, steady switch, 390 px')
} finally {
  await browser?.close()
  await server.close()
}
