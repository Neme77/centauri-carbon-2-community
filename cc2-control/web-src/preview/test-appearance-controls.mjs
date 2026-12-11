// Check the visible effect of the real Appearance controls, beyond saving their values.
import assert from 'node:assert/strict'
import { createServer } from 'vite'
import { chromium } from 'playwright'
import { fileURLToPath } from 'node:url'
import path from 'node:path'

const root = fileURLToPath(new URL('..', import.meta.url))
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' }, logLevel: 'error' })
let browser
try {
  await server.listen()
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}) })
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  const origin = server.resolvedUrls.local[0]
  const gap = async () => {
    await page.goto(origin + '#dashboard')
    return page.locator('.cc2-dashboard').evaluate(el => parseFloat(getComputedStyle(el).rowGap))
  }
  const spacing = async value => {
    await page.goto(origin + '#appearance/advanced')
    await page.getByLabel('Spacing', { exact: true }).selectOption(String(value))
    await page.waitForFunction(value => document.documentElement.style.getPropertyValue('--cc2-space') === value, String([0.82,1,1.18][value]))
  }
  await page.goto(origin + '#appearance/advanced')
  await page.getByRole('heading', { name: 'Appearance', exact: true }).waitFor()
  const normal = await gap()
  await spacing(0)
  const tight = await gap()
  await spacing(2)
  const roomy = await gap()
  assert(tight < normal && normal < roomy, `spacing control must change the visible gap: ${tight}, ${normal}, ${roomy}`)

  await page.goto(origin + '#appearance/advanced')
  const heading = page.getByRole('heading', { name: 'Appearance', exact: true })
  const before = await heading.evaluate(el => parseFloat(getComputedStyle(el).fontSize))
  const scale = page.getByLabel('Text size', { exact: true })
  const bounds = await scale.boundingBox()
  assert(bounds, 'text size slider is visible')
  await scale.click({ position: { x: bounds.width - 1, y: bounds.height / 2 } })
  await page.waitForFunction(() => Math.abs(Number(document.documentElement.style.getPropertyValue('--cc2-font-scale')) - 1.3) < 0.001, undefined, { timeout: 5000 })
  const after = await heading.evaluate(el => parseFloat(getComputedStyle(el).fontSize))
  assert(Math.abs(after / before - 1.3) < 0.02, `text size must scale the displayed heading: ${before} -> ${after}`)
  const radius = page.getByLabel('Corner radius', { exact: true })
  const saved = page.waitForResponse(response => {
    if (!response.url().endsWith('/api/appearance') || response.request().method() !== 'PUT') return false
    const body = response.request().postDataJSON()
    return body.dashboard?.scale === 1.3 && body.dashboard?.radius === 24
  })
  await radius.focus()
  await radius.press('End')
  await page.waitForFunction(() => document.documentElement.style.getPropertyValue('--radius-card') === '24px', undefined, { timeout: 5000 })
  assert.equal(await page.locator('.cc2-appearance section').first().evaluate(el => parseFloat(getComputedStyle(el).borderRadius)), 24)
  await page.setViewportSize({ width: 390, height: 1000 })
  await page.waitForFunction(() => document.documentElement.scrollWidth <= innerWidth + 1, undefined, { timeout: 5000 })
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth > innerWidth + 1), false, 'maximum text size fits the phone viewport')
  assert.equal((await saved).status(), 200, 'the debounced save persists both sliders')
  await page.reload()
  await page.waitForFunction(() => document.documentElement.style.getPropertyValue('--radius-card') === '24px' && Number(document.documentElement.style.getPropertyValue('--cc2-font-scale')) === 1.3)
  console.log(`PASS appearance controls: actual gaps ${tight}/${normal}/${roomy}px; heading ${before}->${after}px; mobile bounds`)
} finally {
  await browser?.close()
  await server.close()
}
