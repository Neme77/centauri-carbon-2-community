import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { createServer } from 'vite'
import { chromium } from 'playwright'

const root = fileURLToPath(new URL('..', import.meta.url))
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' }, logLevel: 'error' })
let browser
try {
  await server.listen()
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}) })
  const page = await browser.newPage({ viewport: { width: 1280, height: 900 } })
  const errors = []
  page.on('pageerror', error => errors.push(error.message))
  let family = '4.5', language = 'en', writes = 0
  await page.addInitScript(() => localStorage.clear())
  await page.route('**/api/preferences', route => route.fulfill({ json: { language, theme: 'dark' } }))
  await page.route('**/api/app-update/status', route => route.fulfill({ json: {
    enabled: true, ready: true, busy: false, installed: '1.2.32', firmware: family, job: '', phase: 'none', version: '',
  } }))
  await page.route('**/api/app-update/catalog', route => route.fulfill({ json: { schema: 1, expires: Math.floor(Date.now() / 1000) + 3600, releases: [] } }))
  for (const action of ['upload', 'download', 'install']) {
    await page.route(`**/api/app-update/${action}`, route => { writes++; return route.fulfill({ status: 409, json: { error: 'unexpected write' } }) })
  }
  for (const [reported, lang, expected] of [['4.5', 'en', '4.5'], ['4.4', 'en', '4.4.4'], ['', 'en', '—'], ['4.5', 'it', '4.5']]) {
    family = reported; language = lang
    const dict = JSON.parse(readFileSync(path.join(root, `public/locales/${lang}.json`), 'utf8'))
    await page.goto(server.resolvedUrls.local[0] + '#settings/updates')
    await page.reload()
    const text = dict['updates.requirements'].replace('{firmware}', expected)
    await page.getByTestId('update-requirements').filter({ hasText: text }).waitFor()
    assert.equal(await page.getByTestId('update-requirements').innerText(), text)
    if (reported === '4.5') assert(!text.includes('V4.4.4'))
  }
  assert.equal(writes, 0)
  assert.deepEqual(errors, [])
  console.log('PASS: update requirements show 4.5, retain the legacy minimum, handle unknown firmware and localize without installation')
} finally {
  await browser?.close()
  await server.close()
}
