import assert from 'node:assert/strict'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const demo = await fixture()
const browser = await chromium.launch(launchOptions)
try {
  const context = await browser.newContext()
  await context.addInitScript(() => {
    localStorage.setItem('cc2-fixture-preferences', '{"language":"en","theme":"dark"}')
  })
  await context.route('**/*', route => {
    const url = new URL(route.request().url())
    if (url.pathname === '/' && !url.port) return route.fulfill({ path: new URL(demo.url).pathname })
    return route.fulfill({
      contentType: 'image/svg+xml',
      body: '<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10"/></svg>',
    })
  })
  const page = await context.newPage()
  const live = async (origin, expected) => {
    await page.goto(origin + '/#dashboard')
    const request = page.waitForRequest(r => r.resourceType() === 'image' && new URL(r.url()).searchParams.has('t'))
    await page.getByRole('button', { name: 'Start live view', exact: true }).click()
    const url = new URL((await request).url())
    url.searchParams.delete('t')
    assert.equal(url.href, expected)
    await page.locator('.cc2-camera-frame img').waitFor()
  }
  await live('http://cc2.example', 'http://cc2.example:8080/')
  const https = 'https://panel.example'
  await live(https, https + '/camera/')

  await page.goto(https + '/#settings/appearance')
  const input = page.getByRole('textbox', { name: 'Camera URL', exact: true })
  const save = page.getByRole('button', { name: 'Save address', exact: true })
  await input.fill('http://cc2.example:8080/')
  assert(await save.isDisabled())
  await input.fill('//other.example/camera/')
  assert(await save.isDisabled())
  await input.fill('/my-camera/?profile=low')
  await save.click()
  await page.reload()
  await input.waitFor()
  assert.equal(await input.inputValue(), '/my-camera/?profile=low')
  await live(https, https + '/my-camera/?profile=low')
  const snapshotRequest = context.waitForEvent('request', r => new URL(r.url()).searchParams.has('snapshot'))
  await page.getByRole('button', { name: 'Snapshot', exact: true }).click()
  const snapshot = new URL((await snapshotRequest).url())
  snapshot.searchParams.delete('snapshot')
  assert.equal(snapshot.href, https + '/my-camera/?profile=low')

  await page.goto(https + '/#settings/appearance')
  await input.fill('')
  await save.click()
  await live(https, https + '/camera/')
  console.log('PASS: direct HTTP, HTTPS proxy, configured stream and snapshot, mixed content rejection and reset')
} finally {
  await browser.close()
  await demo.cleanup()
}
