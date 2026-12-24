import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

// Settings > Integrations > Printer options: the bed calibration default and the front cover sensor switch,
// including the confirmation and guarded restart; then the print dialog pre-selecting calibration.
const root = fileURLToPath(new URL('..', import.meta.url))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser
try {
  await server.listen()
  const origin = server.resolvedUrls.local[0].replace(/\/$/, '')
  browser = await chromium.launch({
    headless: true,
    ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH, args: ['--no-sandbox'] } : {}),
  })
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  const errors = [], prefsPut = [], coverPosts = [], restarts = [], starts = []
  page.on('pageerror', e => errors.push(e.message))
  const prefs = { language: 'en', theme: 'dark', adaptive_leveling: false }
  const cover = {
    ok: true,
    supported: true,
    editable: true,
    disabled: false,
    custom: false,
    pending_restart: false,
    pending_conflict: false,
    pending_value: null,
    restart: 'none',
  }
  await page.route('**/api/preferences', r => {
    if (r.request().method() === 'GET') return r.fulfill({ json: { ...prefs } })
    assert.equal(r.request().headers()['x-cc2-request'], '1', 'preference changes carry the mutation marker')
    const body = JSON.parse(r.request().postData() || '{}')
    prefsPut.push(body)
    Object.assign(prefs, body)
    return r.fulfill({ json: { saved: true } })
  })
  await page.route('**/api/cover-sensor/restart', r => {
    restarts.push(r.request().postData())
    assert.equal(r.request().headers()['x-cc2-request'], '1')
    cover.pending_restart = false
    cover.pending_conflict = false
    cover.restart = 'none'
    return r.fulfill({ status: 202, json: { ok: true, restarting: true } })
  })
  await page.route('**/api/cover-sensor', r => {
    if (r.request().method() === 'POST') {
      const body = r.request().postData()
      coverPosts.push(body)
      assert.equal(r.request().headers()['x-cc2-request'], '1')
      cover.disabled = body === 'disable'
      cover.pending_restart = true
      cover.pending_conflict = false
      cover.pending_value = body === 'disable'
    }
    return r.fulfill({ json: { ...cover } })
  })
  await page.route('**/api/app-update/status', r => r.fulfill({ json: { enabled: false, ready: true, busy: false } }))
  await page.goto(`${origin}/#settings/integrations`)
  const adaptive = page.getByRole('switch', { name: 'Calibrate bed before every print', exact: true })
  const sensor = page.getByRole('switch', { name: 'Front cover sensor', exact: true })
  await adaptive.waitFor()
  await page.getByRole('heading', { name: 'Printer options', exact: true }).waitFor()
  assert.equal(await adaptive.getAttribute('aria-checked'), 'false')
  await sensor.waitFor()
  assert.equal(await sensor.getAttribute('aria-checked'), 'true')

  // Default bed calibration: saved with the other preferences, shown as on after the reply.
  await page.getByText('Pre-selects bed calibration', { exact: false }).waitFor()
  await adaptive.click()
  await page.waitForFunction(() => [...document.querySelectorAll('[data-adaptive-leveling] [role=switch]')].some(b => b.getAttribute('aria-checked') === 'true'))
  assert.deepEqual(prefsPut, [{ adaptive_leveling: true }])
  assert.equal(prefs.adaptive_leveling, true)
  await adaptive.click()
  await page.waitForFunction(() => document.querySelector('[data-adaptive-leveling] [role=switch]')?.getAttribute('aria-checked') === 'false')
  assert.deepEqual(prefsPut.at(-1), { adaptive_leveling: false })
  await adaptive.click()
  await page.waitForFunction(() => document.querySelector('[data-adaptive-leveling] [role=switch]')?.getAttribute('aria-checked') === 'true')

  // Front cover sensor: the change is confirmed before saving; cancelling it writes nothing.
  await page.getByText('Disable it for a printed front cover without a magnet', { exact: false }).waitFor()
  const warning = page.locator('[data-cover-sensor-warning]')
  await warning.getByText('Warning: using this option with the stock fan cover may lead to toolhead damage.', { exact: true }).waitFor()
  assert.ok((await warning.getAttribute('class'))?.includes('text-red'), 'the warning is shown as a red notice')
  const dialog = page.getByRole('dialog')
  await sensor.click()
  await dialog.getByText('Disable the front cover sensor?', { exact: false }).waitFor()
  await dialog.getByText('with the stock fan cover it may lead to toolhead damage', { exact: false }).waitFor()
  await dialog.getByRole('button', { name: 'Cancel', exact: true }).click()
  await dialog.waitFor({ state: 'hidden' })
  assert.deepEqual(coverPosts, [], 'cancelling the change must not write autosave.cfg')
  assert.deepEqual(restarts, [])
  assert.equal(await sensor.getAttribute('aria-checked'), 'true')
  assert.equal(await page.getByText('Restart the printer to apply the cover sensor setting.', { exact: true }).count(), 0)

  // Confirming saves the change, then offers Restart now or Restart later; later leaves the pending notice.
  await sensor.click()
  await dialog.getByText('Disable the front cover sensor?', { exact: false }).waitFor()
  await dialog.getByRole('button', { name: 'Confirm', exact: true }).click()
  await dialog.getByRole('button', { name: 'Restart later', exact: true }).waitFor()
  assert.deepEqual(coverPosts, ['disable'])
  assert.deepEqual(restarts, [])
  await dialog.getByText('The cover sensor setting is saved and applies after a printer restart.', { exact: false }).waitFor()
  await dialog.getByRole('button', { name: 'Restart later', exact: true }).click()
  await dialog.waitFor({ state: 'hidden' })
  assert.deepEqual(restarts, [])
  await page.getByText('Restart the printer to apply the cover sensor setting.', { exact: true }).waitFor()
  assert.equal(await sensor.getAttribute('aria-checked'), 'false')
  const restart = page.locator('[data-cover-sensor]').getByRole('button', { name: 'Restart printer', exact: true })
  await restart.click()
  await dialog.getByText('Restart the printer now to apply the cover sensor setting?', { exact: false }).waitFor()
  await dialog.getByRole('button', { name: 'Confirm', exact: true }).click()
  assert.deepEqual(restarts, ['RESTART'])
  await page.getByText('Restart the printer to apply the cover sensor setting.', { exact: true }).waitFor({ state: 'hidden' })

  // Turning the sensor back on confirms before saving and restarts at once from the dialog.
  await sensor.click()
  await dialog.getByText('Enable the front cover sensor again?', { exact: false }).waitFor()
  await dialog.getByRole('button', { name: 'Confirm', exact: true }).click()
  await dialog.getByRole('button', { name: 'Restart now', exact: true }).waitFor()
  assert.deepEqual(coverPosts, ['disable', 'enable'])
  await dialog.getByRole('button', { name: 'Restart now', exact: true }).click()
  await dialog.waitFor({ state: 'hidden' })
  assert.deepEqual(restarts, ['RESTART', 'RESTART'])
  await page.getByText('Restart the printer to apply the cover sensor setting.', { exact: true }).waitFor({ state: 'hidden' })
  assert.equal(await sensor.getAttribute('aria-checked'), 'true')

  // A native SAVE_CONFIG that dropped the staged override is reported; saving again repairs it.
  Object.assign(cover, { disabled: false, pending_restart: false, pending_conflict: true, pending_value: true })
  await page.reload()
  await sensor.waitFor()
  await page.getByText('The printer rewrote its configuration and dropped the staged change.', { exact: false }).waitFor()
  assert.equal(await sensor.getAttribute('aria-checked'), 'true')
  await sensor.click()
  await dialog.getByText('Disable the front cover sensor?', { exact: false }).waitFor()
  await dialog.getByRole('button', { name: 'Confirm', exact: true }).click()
  await dialog.getByRole('button', { name: 'Restart later', exact: true }).waitFor()
  assert.deepEqual(coverPosts, ['disable', 'enable', 'disable'])
  await dialog.getByRole('button', { name: 'Restart later', exact: true }).click()
  await page.getByText('Restart the printer to apply the cover sensor setting.', { exact: true }).waitFor()
  await page.setViewportSize({ width: 390, height: 844 })
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), true, 'no horizontal scroll on a phone')
  await page.setViewportSize({ width: 1440, height: 1000 })

  // Print dialog: with the setting on, "Calibrate bed before printing" starts checked and sends calibrate.
  await page.route('**/api/gcode-files/inspect', r => r.fulfill({ json: { tools: [0], bed_temperature: 60, nozzle_diameter: 0.4 } }))
  await page.route('**/api/canvas', r => r.fulfill({ json: { available: false } }))
  await page.route('**/api/mesh', r => r.fulfill({ json: { result: { status: { bed_mesh: { profiles: { default: {}, default1: {} } } } } } }))
  await page.route('**/api/plates', r => r.fulfill({ json: { available: false } }))
  await page.route('**/api/external-filament', r => r.fulfill({ json: { experiment: false } }))
  await page.route('**/api/gcode-files/print', r => {
    starts.push(r.request().postData())
    return r.fulfill({ status: 202, json: { accepted: true } })
  })
  await page.goto(`${origin}/#files`)
  await Promise.all([page.waitForEvent('load'), page.selectOption('#preview-scene', 'idle')])
  const openPrint = async () => {
    await page.getByRole('button', { name: 'Print', exact: true }).first().click()
    const print = page.getByRole('dialog')
    await print.waitFor()
    return print
  }
  let print = await openPrint()
  const calibrate = print.getByRole('checkbox', { name: 'Calibrate bed before printing', exact: true })
  assert.equal(await calibrate.isChecked(), true)
  await print.getByText('Calibration will follow the G-code: adaptive when supported, otherwise full-bed.', { exact: true }).waitFor()
  await print.getByRole('button', { name: 'Start print', exact: true }).click()
  await print.waitFor({ state: 'hidden' })
  assert.equal(starts.at(-1).split('\n')[4], 'calibrate')
  // The operator can still opt out for a single print.
  print = await openPrint()
  await print.getByRole('checkbox', { name: 'Calibrate bed before printing', exact: true }).uncheck()
  await print.getByRole('button', { name: 'Start print', exact: true }).click()
  await print.waitFor({ state: 'hidden' })
  assert.equal(starts.at(-1).split('\n')[4], 'saved')
  // With the setting off the dialog starts unchecked as before.
  prefs.adaptive_leveling = false
  await page.goto(`${origin}/#files`)
  await Promise.all([page.waitForEvent('load'), page.selectOption('#preview-scene', 'idle')])
  print = await openPrint()
  assert.equal(await print.getByRole('checkbox', { name: 'Calibrate bed before printing', exact: true }).isChecked(), false)
  await print.getByRole('button', { name: 'Cancel', exact: true }).click()
  assert.deepEqual(errors, [])
  console.log('PASS: printer options settings (bed calibration default and front cover sensor switch, restart prompt, conflict repair) and print dialog pre-selection')
} finally {
  await browser?.close()
  await server.close()
}
