import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

// Two otherwise identical spools stay distinct in the inventory and keep a six-digit Canvas colour.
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
  page.on('pageerror', e => errors.push(e.message))
  page.on('request', r => {
    if (r.method() !== 'POST' || !r.url().includes('/api/spools/')) return
    assert.equal(r.headers()['x-cc2-request'], '1', 'spool changes carry the mutation marker')
    posts.push([new URL(r.url()).pathname, r.postData() || ''])
  })
  await page.route('**/api/preferences', r => r.fulfill({ json: { language: 'en', theme: 'dark' } }))
  // A colour row: identical spools of one kind; its spools show once it is opened.
  const stack = label => page.locator('[data-stack]').filter({ has: page.getByText(label, { exact: true }) })
  const expand = async label => {
    const head = stack(label).locator('button').first()
    if ((await head.getAttribute('aria-expanded')) !== 'true') await head.click()
  }
  await page.goto(`${origin}/#spools`)
  await page.selectOption('#preview-scene', 'idle')
  await page.getByRole('heading', { name: 'Spools', exact: true }).waitFor()
  const dialog = page.getByRole('dialog', { name: /^(New|Edit) spool$/ })
  const optical = dialog.getByLabel('Optical appearance')
  const save = async () => {
    await dialog.getByRole('button', { name: 'Save', exact: true }).click()
    await dialog.waitFor({ state: 'hidden' })
    assert.match(posts.at(-1)[1], /^color=#FFFFFF$/m)
  }
  for (const kind of ['opaque', 'transparent']) {
    await page.getByRole('button', { name: 'Add spool' }).click()
    await dialog.getByLabel('Name', { exact: true }).fill('Crystal')
    await dialog.getByLabel('Material', { exact: true }).fill('PETG')
    await dialog.getByLabel('Filament colour').last().fill('#FFFFFF')
    assert.equal(await optical.inputValue(), 'opaque')
    if (kind !== 'opaque') await optical.selectOption(kind)
    await save()
  }
  assert.match(posts.at(-1)[1], /^optical=transparent$/m)
  await stack('Crystal').waitFor()
  await expand('Crystal · Transparent')
  await stack('Crystal · Transparent').getByRole('button', { name: 'Edit', exact: true }).click()
  assert.equal(await optical.inputValue(), 'transparent')
  await optical.selectOption('translucent')
  await save()
  await expand('Crystal · Translucent')
  await stack('Crystal · Translucent').getByRole('button', { name: 'Add another like this' }).click()
  assert.equal(await optical.inputValue(), 'translucent')
  await save()
  await stack('Crystal · Translucent').getByText('×2', { exact: true }).waitFor()
  assert.deepEqual(errors, [])
  console.log('PASS optical labels, grouping, editing, copy and RGB fallback')
} finally {
  await browser?.close()
  await server.close()
}
