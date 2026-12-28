/* Offline UI test of the shipped single-page build. Every route is intercepted. */
import assert from 'node:assert/strict'
import { chromium } from 'playwright'
import { readFile } from 'node:fs/promises'
const web = new URL('../../web/', import.meta.url)
const html = await readFile(new URL('index.html', web))
const browser = await chromium.launch({
  headless: true,
  ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}),
  args: ['--disable-background-networking'],
})
try {
  const page = await browser.newPage({ serviceWorkers: 'block', viewport: { width: 1180, height: 900 } })
  page.setDefaultTimeout(7500)
  const errors = [], changes = [], gets = []
  page.on('pageerror', e => errors.push(e.message))
  let state = { enabled: false, tls: true, ip: '', status: 'off' }
  await page.route('**/*', async route => {
    const req = route.request()
    const { origin, pathname } = new URL(req.url())
    if (origin !== 'http://cc2.invalid') return route.abort()
    if (pathname === '/') return route.fulfill({ contentType: 'text/html', body: html })
    if (pathname === '/api/ha-mqtt') {
      if (req.method() === 'GET') gets.push(req.headers()['x-cc2-lan'])
      else {
        changes.push({ body: JSON.parse(req.postData()), lan: req.headers()['x-cc2-lan'], guard: req.headers()['x-cc2-request'] })
        const { body, lan } = changes.at(-1)
        if (lan !== 'a-test-code') return route.fulfill({ status: 401, json: { error: 'LAN code rejected' } })
        state = { ...state, ...body, status: body.enabled ? 'online' : 'off' }
      }
      return route.fulfill({ json: state })
    }
    const ok = { configured: true, mqtt_connected: true, mqtt_registered: true, snapshot_received: true, version: '1.2.43', clock_valid: true }
    const fixture = {
      '/api/preferences': { language: 'en', theme: 'dark' },
      '/api/health': ok, '/api/setup': ok,
      '/api/printer': { machine_status: 1, print_state: 'standby' },
      '/api/experiments': { ready: false },
      '/api/app-update/status': { enabled: false, installed: '1.2.43', firmware: '4.5' }
    }
    return route.fulfill({ json: fixture[pathname] || {} })
  })
  await page.goto('http://cc2.invalid/#settings/integrations')
  const box = page.locator('details').filter({ hasText: 'MQTT Discovery' })
  await box.locator('summary').click()
  const toggle = box.getByRole('button', { name: /^(Enable|Disable)$/ })
  await page.locator('#ha-transport').waitFor()
  assert.equal(await page.locator('#ha-transport').inputValue(), 'tls')
  assert.equal(await toggle.isDisabled(), true)
  await page.waitForTimeout(5150)
  assert.equal(gets.length, 1)
  assert.equal(changes.length, 0)
  await page.locator('#ha-transport').selectOption('lan')
  await page.locator('#ha-broker').fill('192.168.10.11')
  await page.locator('#ha-lan').fill('a-test-code')
  await toggle.click()
  await box.getByText('Connected', { exact: true }).waitFor()
  await page.setViewportSize({ width: 375, height: 800 })
  await box.scrollIntoViewIfNeeded()
  if (process.env.HA_CAPTURE) {
    await box.screenshot({path:process.env.HA_CAPTURE})
    console.log(await box.evaluate(e=>[e.clientWidth,e.scrollWidth,...[...e.querySelectorAll('*')].filter(k=>k.scrollWidth>k.clientWidth+3 && k.clientWidth).map(k=>[k.tagName,k.clientWidth,k.scrollWidth])]))
  }
  assert.ok(await box.evaluate(e => e.scrollWidth <= e.clientWidth+2))
  await page.locator('#ha-lan').fill('a-test-code')
  await toggle.click()
  await box.getByText('Off', { exact: true }).waitFor()
  assert.deepEqual(changes.map(m=>m.body),[{enabled:true,tls:false,ip:'192.168.10.11'},{enabled:false}])
  assert.ok(changes.every(m => m.lan === 'a-test-code' && m.guard === '1'))
  assert.ok(gets.every(g => g === undefined))
  assert.equal(await page.locator('#ha-lan').inputValue(), '')
  assert.deepEqual(errors, [])
  console.log('HA_UI_OK')
} finally {
  await browser.close()
}
