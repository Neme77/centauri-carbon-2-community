import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

// Exercise only the preview UI. Intercept movement requests before the demo backend.
const root = fileURLToPath(new URL('..', import.meta.url))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser
try {
  await server.listen()
  const origin = server.resolvedUrls.local[0].replace(/\/$/, '')
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}) })
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  const errors = [], posts = []
  page.setDefaultTimeout(6500)
  page.on('pageerror', e => errors.push(e.message))
  await page.route('**/api/preferences', r => r.fulfill({ json: { language: 'en', theme: 'dark' } }))
  await page.route('**/api/control', r => {
    const req = r.request()
    posts.push([req.method(), req.headers()['x-cc2-request'], req.postData()])
    return r.fulfill({ json: { accepted: true } })
  })
  const scene = name => Promise.all([page.waitForEvent('load'), page.selectOption('#preview-scene', name)])
  await page.goto(origin + '/#control')
  await scene('idle')
  const movement = page.locator('.cc2-movement')
  const order = movement.getByRole('combobox', { name: 'Manual homing order' })
  const all = movement.getByRole('button', { name: 'Home All', exact: true })
  const x = movement.getByRole('button', { name: 'Home X', exact: true })
  assert.equal(await order.inputValue(), 'ALL')
  await movement.getByText(/Prints and calibrations/).waitFor()
  await order.selectOption('YXZ')
  assert.deepEqual(posts, [])
  const click = async target => {
    await Promise.all([page.waitForResponse('**/api/control'), target.click()])
    assert.ok(await order.isDisabled() && await all.isDisabled() && await x.isDisabled())
  }
  await click(all)
  await click(x)
  await order.selectOption('ALL')
  await click(all)
  assert.deepEqual(posts, ['home:YXZ', 'home:X', 'home:ALL'].map(a => ['POST', '1', a]))
  await scene('printing')
  await order.waitFor()
  assert.ok(await order.isDisabled() && await all.isDisabled() && await x.isDisabled())
  assert.deepEqual(errors, [])
  console.log('PASS manual order, selection without movement, single request, lockout, individual X and printing')
} finally {
  await browser?.close()
  await server.close()
}
