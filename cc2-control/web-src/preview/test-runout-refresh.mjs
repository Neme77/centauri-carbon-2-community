import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import { readFileSync } from 'node:fs'
import { chromium } from 'playwright'
import { createServer } from 'vite'

const root = fileURLToPath(new URL('../', import.meta.url))
const server = await createServer({ root, mode: 'demo', server: { host: '127.0.0.1', port: 0 } })
const en = JSON.parse(readFileSync(new URL('../public/locales/en.json', import.meta.url)))
let browser
try {
  await server.listen()
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}) })
  const errors = []
  for (const width of [390, 1440]) {
    const page = await browser.newPage({ viewport: { width, height: 860 } })
    page.setDefaultTimeout(12000)
    const posts = []
    const job = { state: 'idle', from: -1, slot: -1, automatic: false, message: '', auto_note: 'slot_not_loaded', auto_waiting: true }
    const state = { available: true, reason: 'none', match_material: true, job, slot: 0, tools: [0], material: 'PLA',
      slots: [{ slot: 1, status: 1, type: 'PLA', color: '#ffffff', eligible: true, same_material: true }] }
    page.on('pageerror', e => errors.push(e.message))
    await page.route('**/*', r => new URL(r.request().url()).hostname === '127.0.0.1' ? r.continue() : r.abort())
    await page.route('**/api/preferences', r => r.fulfill({ json: { language: 'en', theme: 'dark' } }))
    await page.route('**/api/printer', async r => {
      const data = await (await r.fetch()).json()
      data.connected = true
      data.print.state = 'paused'
      return r.fulfill({ json: data })
    })
    await page.route('**/api/runout', r => r.fulfill({ json: state }))
    await page.route('**/api/runout/*', r => { posts.push(r.request().postData()); return r.fulfill({ status: 409, json: { accepted: false } }) })
    await page.goto(server.resolvedUrls.local[0] + '#dashboard')
    const card = page.locator('[data-runout-continue]')
    await card.getByText(en['runout.checking_slots']).waitFor()
    assert.equal(await card.getByRole('button').count(), 0)
    assert.equal(await card.evaluate(e => e.scrollWidth <= e.clientWidth), true)
    job.auto_waiting = false
    job.auto_note = 'source_material_unknown'
    await card.getByText(en['runout.source_unknown']).waitFor()
    const manual = card.getByRole('button', { name: /Continue from slot 2/ })
    await manual.waitFor()
    assert.equal(await manual.isEnabled(), true)
    job.auto_note = 'no_matching_slot'
    await card.getByText(en['runout.no_match_auto']).waitFor()
    Object.assign(job, { state: 'running', automatic: true, slot: 1, auto_note: '' })
    await card.getByText('Loading slot 2 and resuming…').waitFor()
    assert.equal(await card.getByRole('button').count(), 0)
    assert.deepEqual(posts, [])
    await page.close()
    console.log('RUNOUT_REFRESH_UI_OK', width)
  }
  assert.deepEqual(errors, [])
} finally {
  await browser?.close()
  await server.close()
}
