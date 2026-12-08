import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { chromium } from 'playwright'
import { fixture, launchOptions, root } from './fixture.mjs'

const demo = await fixture()
const browser = await chromium.launch(launchOptions)
try {
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  const errors = []
  page.on('pageerror', e => errors.push(e.message))
  await page.goto(demo.url + '#settings')
  await page.getByRole('tab').nth(2).click()
  const language = page.locator('main select:has(option[value="pt"])')
  assert.equal(await language.locator('option[value="pt"]').textContent(), 'Português (Portugal)')
  await language.selectOption('pt')
  await page.waitForFunction(() => document.documentElement.lang === 'pt')
  assert.equal(await page.evaluate(() => window.__CC2_PREVIEW.preferences.language), 'pt')
  await page.reload()
  await page.waitForFunction(() => document.documentElement.lang === 'pt')
  const labels = JSON.parse(await readFile(path.join(root, 'public/locales/pt.json'), 'utf8'))
  for (const tab of ['control', 'canvas', 'settings']) {
    await page.evaluate(t => { location.hash = '#' + t }, tab)
    if (tab === 'control') {
      await page.getByRole('heading', { name: labels['common.control'], exact: true }).waitFor()
    }
    if (tab === 'canvas') {
      await page.getByRole('button', { name: labels['canvas.reset_all'], exact: true }).click()
      await page.getByText(labels['canvas.reset_all_confirm'], { exact: true }).waitFor()
      await page.getByRole('button', { name: labels['common.cancel'], exact: true }).click()
      assert.equal((await page.evaluate(() => window.__CC2_PREVIEW.commands)).length, 0)
    }
    for (const width of [1440, 768, 390]) {
      await page.setViewportSize({ width, height: 1000 })
      await page.waitForTimeout(100)
      assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), `pt/${tab}/${width} overflow`)
    }
  }
  const context = await browser.newContext({ locale: 'pt-PT' })
  await context.addInitScript(() => localStorage.setItem('cc2-fixture-preferences', '{"language":""}'))
  const automatic = await context.newPage()
  await automatic.goto(demo.url + '#control')
  await automatic.waitForFunction(() => document.documentElement.lang === 'pt')
  await context.close()
  assert.deepEqual(errors, [])
  console.log('PASS: Portuguese selection, persistence, pt-PT detection, translated dialog and responsive layouts')
} finally {
  await browser.close()
  await demo.cleanup()
}
