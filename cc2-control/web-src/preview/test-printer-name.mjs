import assert from 'node:assert/strict'
import { createServer } from 'vite'
import { chromium } from 'playwright'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { readFileSync } from 'node:fs'

// The printer name (Settings, Appearance): saved with its own button, checked as the printer checks it, shown in the
// tab title and the header once it is not the default, and the Spoolman note while it is being changed. Demo backend
// only (no printer).
const root = fileURLToPath(new URL('..', import.meta.url))
const en = JSON.parse(readFileSync(path.join(root, 'public/locales/en.json'), 'utf8'))
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser
try {
  await server.listen()
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}) })
  const origin = server.resolvedUrls.local[0]
  const errors = []
  const puts = []
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  page.on('pageerror', e => errors.push(e.message))
  page.on('request', r => {
    if (r.url().endsWith('/api/preferences') && r.method() === 'PUT') puts.push(JSON.parse(r.postData()))
  })
  const input = page.locator('#printer-name')
  const save = page.getByRole('button', { name: en['settings.save_printer_name'], exact: true })
  const brand = page.locator('.cc2-full-brand h1')

  // 1. The default: the field shows CC2, the title and the header say what they always said.
  await page.goto(origin + '#settings/appearance')
  await input.waitFor()
  assert.equal(await input.inputValue(), 'CC2')
  assert.ok(await save.isDisabled())
  assert.match(await page.title(), / · Centauri Carbon 2$/)
  assert.ok((await brand.innerText()).includes('Control Center'))

  // 2. A name that the printer would refuse: told, Save locked, nothing sent (spaces at either end are trimmed).
  for (const bad of ['a  b', 'Left<1>', 'x'.repeat(24) + 'y', 'Ля', 'a/b']) {
    await input.fill(bad)
    if ((await input.inputValue()) !== bad) continue // maxLength cuts the 25th character: also not sent
    assert.ok(await save.isDisabled(), bad)
    await page.getByText(en['settings.printer_name_invalid']).waitFor()
  }
  assert.equal(puts.length, 0)

  // 3. A good name: the Spoolman note while it differs, saved, then in the tab title and the header.
  await input.fill('  Farm 07 left ')
  await page.getByText(en['settings.printer_name_spoolman']).waitFor()
  await save.click()
  await page.getByText(en['settings.printer_name_saved']).first().waitFor()
  assert.deepEqual(puts.at(-1), { printer_name: 'Farm 07 left' })
  await page.waitForFunction(() => document.title.endsWith(' · Farm 07 left'))
  assert.ok((await brand.innerText()).includes('Farm 07 left'))
  assert.equal(await page.getByText(en['settings.printer_name_spoolman']).count(), 0)

  // 4. After a reload it comes from the printer again; another page keeps it in the title.
  await page.reload()
  await input.waitFor()
  assert.equal(await input.inputValue(), 'Farm 07 left')
  await page.goto(origin + '#dashboard')
  await page.waitForFunction(() => document.title.endsWith(' · Farm 07 left'))

  // 5. Back to the default: the title and the header as before.
  await page.goto(origin + '#settings/appearance')
  await input.waitFor()
  await input.fill('CC2')
  await save.click()
  await page.waitForFunction(() => document.title.endsWith(' · Centauri Carbon 2'))
  assert.ok((await brand.innerText()).includes('Control Center'))

  // 6. A phone: no horizontal scroll with the longest name.
  await page.setViewportSize({ width: 390, height: 900 })
  await input.fill('n'.repeat(24))
  await save.click()
  await page.waitForFunction(() => document.title.endsWith(' · ' + 'n'.repeat(24)))
  const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth)
  assert.ok(overflow <= 0, `overflow ${overflow}`)
  assert.deepEqual(errors, [])
  console.log('PASS: printer name: default CC2, refused names locked, saved name in the tab title and header, survives a reload, default restores the old title, 390 px')
} finally {
  await browser?.close()
  await server.close()
}
