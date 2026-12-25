import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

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
  page.setDefaultTimeout(9000)
  const forbidden = []
  await page.route('**/*', route => {
    const u = new URL(route.request().url())
    if (u.origin !== origin || u.pathname.includes('cover-sensor')) {
      forbidden.push(u.pathname)
      return route.abort()
    }
    return route.continue()
  })
  const errors = [], prefsPut = [], starts = []
  page.on('pageerror', e => errors.push(e.message))
  const prefs = { language: 'en', theme: 'dark', adaptive_leveling: false }
  await page.route('**/api/preferences', r => {
    if (r.request().method() === 'GET') return r.fulfill({ json: { ...prefs } })
    assert.equal(r.request().headers()['x-cc2-request'], '1', 'preference changes carry the mutation marker')
    const body = JSON.parse(r.request().postData() || '{}')
    prefsPut.push(body)
    Object.assign(prefs, body)
    return r.fulfill({ json: { saved: true } })
  })
  await page.route('**/api/app-update/status', r => r.fulfill({ json: { enabled: false, ready: true, busy: false } }))
  await page.goto(`${origin}/#settings/integrations`)
  const adaptive = page.getByRole('switch', { name: 'Calibrate bed before every print', exact: true })
  await adaptive.waitFor()
  assert.equal(await page.locator('[data-cover-sensor]').count(), 0)
  await page.getByRole('heading', { name: 'Printer options', exact: true }).waitFor()
  assert.equal(await adaptive.getAttribute('aria-checked'), 'false')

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
  assert.deepEqual(forbidden, [])
  console.log('PASS: bed calibration preference, print dialog and per-print override')
} finally {
  await browser?.close()
  await server.close()
}
