// Printer clock from the browser (src/lib/clock.ts, src/clock_sync.h): the page sends its time to POST /api/clock
// (milliseconds) only when GET /api/health reports "clock_valid": false. A printer whose clock is right gets no request
// at all; while the printer refuses because it is busy (409) the page asks again, at most every five minutes, and once
// the clock is set (health reports it valid) nothing more is sent.
import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

const root = fileURLToPath(new URL('..', import.meta.url))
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
  const start = new Date('2026-12-11T09:30:00Z').getTime()
  await page.clock.install({ time: start })

  const sent = []
  let clockValid // undefined: the demo's own health (no field, like an older CC2 Control)
  let answer = { status: 409, json: { clock: 'unchanged', error: 'The printer is not idle', now: 95 } }
  await page.route('**/api/health', async route => {
    const response = await route.fetch()
    const json = await response.json()
    if (clockValid !== undefined) json.clock_valid = clockValid
    return route.fulfill({ response, json })
  })
  await page.route('**/api/clock', route => {
    if (route.request().method() !== 'POST') return route.fallback()
    sent.push(route.request().postData())
    return route.fulfill(answer)
  })

  await page.goto(origin)
  await page.locator('#cc2-preview-banner').waitFor()

  // A right clock, or no field: nothing is ever sent.
  await page.clock.runFor(2 * 60_000)
  assert.equal(sent.length, 0, 'no request while the clock is right')
  clockValid = true
  await page.clock.runFor(2 * 60_000)
  assert.equal(sent.length, 0, 'no request when health reports the clock valid')

  // 1970: the next health poll (every 30 s) sends the browser time.
  clockValid = false
  await page.clock.runFor(31_000)
  await expectCount(1, 'the browser time is sent once health reports a wrong clock')
  const first = Number(sent[0])
  assert.ok(Number.isInteger(first) && first >= start && first < start + 10 * 60_000, `milliseconds of the browser clock: ${sent[0]}`)

  // Busy printer: health keeps reporting it, but the page asks again only after five minutes.
  await page.clock.runFor(4 * 60_000)
  assert.equal(sent.length, 1, 'no new request within five minutes')
  answer = { status: 200, json: { clock: 'set', now: 1796981400 } }
  await page.clock.runFor(2 * 60_000)
  await expectCount(2, 'asked again after five minutes while the printer was busy')

  // Set: health reports the clock valid, nothing more is sent.
  clockValid = true
  await page.clock.runFor(20 * 60_000)
  assert.equal(sent.length, 2, 'nothing more after the clock was set')
  assert.deepEqual(errors, [], 'no page errors')
  console.log('PASS printer clock: nothing sent while right, sent when health reports 1970, asked again while busy, stopped once set')

  async function expectCount(n, message) {
    for (let i = 0; i < 50 && sent.length < n; i++) await page.waitForTimeout(100)
    assert.equal(sent.length, n, message)
  }
} finally {
  await browser?.close()
  await server.close()
}
