// Settings > About shows the firmware the printer runs as its display shows it (GET /api/firmware/versions serves the
// display's versions.json, src/firmware_versions.h): every entry, nested ones as dotted names, whatever the fields are
// called; and a plain "not available" when the printer has no such file (printer: null) or the route is missing.
import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { readFileSync } from 'node:fs'
import { createServer } from 'vite'
import { chromium } from 'playwright'

const root = fileURLToPath(new URL('..', import.meta.url))
const en = JSON.parse(readFileSync(path.join(root, 'public/locales/en.json'), 'utf8'))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' }, logLevel: 'error' })
let browser
try {
  await server.listen()
  browser = await chromium.launch({
    headless: true,
    ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH, args: ['--no-sandbox'] } : process.env.CC2_BROWSER_EXECUTABLE ? { executablePath: process.env.CC2_BROWSER_EXECUTABLE } : {}),
  })
  const origin = server.resolvedUrls.local[0].replace(/\/$/, '')
  const errors = []
  const page = await browser.newPage({ viewport: { width: 1280, height: 900 } })
  page.on('pageerror', e => errors.push(e.message))

  let reply = { community_firmware: '4.4', printer: { ota_version: '02.01.01.13', mcu: { main: '1.2', extruder: null }, parts: ['a', 7] } }
  let status = 200
  await page.route('**/api/firmware/versions', route => route.fulfill({ status, json: reply }))

  const open = async () => {
    await page.goto(`${origin}/#settings/about`)
    await page.reload() // a hash change alone keeps the page: load it again, as a user opening it would
    await page.getByTestId('community-firmware').waitFor()
    await page.waitForFunction(() => document.querySelector('[data-testid="printer-firmware"]')?.textContent !== '…')
  }
  await open()
  assert.equal(await page.getByTestId('community-firmware').innerText(), '4.4')
  const names = await page.locator('[data-testid="printer-firmware"] dt').allInnerTexts()
  const values = await page.locator('[data-testid="printer-firmware"] dd').allInnerTexts()
  assert.deepEqual(names, ['ota_version', 'mcu.main', 'mcu.extruder', 'parts.0', 'parts.1'])
  assert.deepEqual(values, ['02.01.01.13', '1.2', '—', 'a', '7'])

  // The actual ELEGOO layout has long dotted names, including arrays of one-field objects.
  reply = { community_firmware: '4.5', printer: {
    machine: { model: 'Centauri Carbon 2' },
    versions: [{ ota_version: '02.02.00.03' }, { toolhead_gd32_version: '00.00.00.00' }],
  } }
  for (const width of [1280, 360]) {
    await page.setViewportSize({ width, height: 900 })
    await open()
    assert.deepEqual(await page.locator('[data-testid="printer-firmware"] dt').allInnerTexts(),
      ['machine.model', 'versions.0.ota_version', 'versions.1.toolhead_gd32_version'])
    assert.deepEqual(await page.locator('[data-testid="printer-firmware"] dd').allInnerTexts(),
      ['Centauri Carbon 2', '02.02.00.03', '00.00.00.00'])
    assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth), true)
    const bounds = await page.getByTestId('printer-firmware').evaluate(element => {
      const parent = element.getBoundingClientRect()
      return [...element.children].every(child => {
        const box = child.getBoundingClientRect()
        return box.left >= parent.left - 1 && box.right <= parent.right + 1
      })
    })
    assert.equal(bounds, true, `Firmware fields must fit at ${width}px`)
  }

  // No versions file on the printer: the row says so, the community version still shows.
  reply = { community_firmware: '4.4', printer: null }
  await open()
  assert.equal(await page.getByTestId('printer-firmware').innerText(), en['settings.printer_firmware_unavailable'])
  assert.equal(await page.getByTestId('community-firmware').innerText(), '4.4')

  // An older CC2 Control without the route.
  status = 404
  reply = { error: 'not found' }
  await open()
  assert.equal(await page.getByTestId('printer-firmware').innerText(), en['settings.printer_firmware_unavailable'])
  assert.equal(await page.getByTestId('community-firmware').innerText(), '—')

  assert.deepEqual(errors, [])
  console.log('PASS: Settings > About shows the printer firmware versions as on the display')
} finally {
  await browser?.close()
  await server.close()
}
