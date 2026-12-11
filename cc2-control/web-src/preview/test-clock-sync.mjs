// Printer clock from the browser (src/lib/clock.ts, src/clock_sync.h): when the page opens it sends the browser time
// to POST /api/clock as milliseconds. While the printer refuses because it is busy (409) the page asks again every
// five minutes; the first "set" (or "valid") answer ends it, so an open page sends nothing more.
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
  let answer = { status: 409, json: { clock: 'unchanged', error: 'The printer is not idle', now: 95 } }
  await page.route('**/api/clock', route => {
    if (route.request().method() !== 'POST') return route.fallback()
    sent.push(route.request().postData())
    return route.fulfill(answer)
  })

  await page.goto(origin)
  await page.locator('#cc2-preview-banner').waitFor()
  await expectCount(1, 'the page sends the browser time once it opens')
  const first = Number(sent[0])
  assert.ok(Number.isInteger(first) && first >= start && first < start + 60_000, `milliseconds of the browser clock: ${sent[0]}`)

  // Busy printer: asked again after five minutes, not before.
  await page.clock.runFor(4 * 60_000)
  assert.equal(sent.length, 1, 'no new request within five minutes')
  answer = { status: 200, json: { clock: 'set', now: 1796981400 } }
  await page.clock.runFor(2 * 60_000)
  await expectCount(2, 'asked again after five minutes while the printer was busy')

  // Set: nothing more is sent while the page stays open.
  await page.clock.runFor(20 * 60_000)
  assert.equal(sent.length, 2, 'nothing more after the clock was set')
  assert.deepEqual(errors, [], 'no page errors')
  console.log('PASS printer clock: sent on opening, asked again while busy, stopped once set')

  async function expectCount(n, message) {
    for (let i = 0; i < 50 && sent.length < n; i++) await page.waitForTimeout(100)
    assert.equal(sent.length, n, message)
  }
} finally {
  await browser?.close()
  await server.close()
}
