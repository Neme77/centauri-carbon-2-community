import assert from 'node:assert/strict'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const lab = await fixture(`
  (() => {
    const fallback = window.fetch
    const state = window.lightLab = { saved: {idle:0,start:false,finish:'keep'}, reads:0, posts:[], leaked:false, manual:0 }
    window.fetch = (input, options={}) => {
      const headers = new Headers(options.headers)
      const lan = headers.get('X-CC2-LAN')
      if (lan && (input !== '/api/auto-light' || options.method !== 'POST')) state.leaked = true
      if (input === '/api/control' && String(options.body).startsWith('light:')) state.manual++
      if (input !== '/api/auto-light') return fallback(input,options)
      const reply = (data,status=200) => Promise.resolve(new Response(JSON.stringify(data),{
        status, headers:{'Content-Type':'application/json'}
      }))
      if (options.method === 'POST') {
        const body = JSON.parse(options.body)
        state.posts.push({ body, marker:headers.get('X-CC2-Request'), lan })
        if (lan !== 'fixture-code') return reply({error:'LAN rejected'},401)
        state.saved=body
      } else state.reads++
      return reply(state.saved)
    }
  })()
`)
let browser
try {
  browser = await chromium.launch(launchOptions)
  const page = await browser.newPage({ offline: true, serviceWorkers: 'block', viewport: { width: 390, height: 844 } })
  page.setDefaultTimeout(5000)
  const errors = []
  page.on('pageerror', e => errors.push(e.message))
  await page.goto(lab.url + '#settings/integrations')
  const it = await page.evaluate(() => window.__CC2_PREVIEW_LOCALES.it)
  const box = page.locator('[data-auto-light]')
  const button = key => box.getByRole('button', { name: it[key], exact: true })
  const enable = button('experiments.enable')
  const disable = button('experiments.disable')
  const cancel = button('common.cancel')
  const timer = box.getByLabel(it['light.idle'])
  const finish = box.getByLabel(it['light.end'])
  const start = box.getByRole('switch', { name: it['light.start'] })
  const code = box.locator('#auto-light-code')
  const save = box.getByRole('button', { name: it['plates.save'], exact: true })
  const state = () => page.evaluate(() => window.lightLab)
  await enable.waitFor()
  assert.equal((await state()).reads, 1)
  assert.equal(await box.locator('.cc2-card-chip svg').count(), 1)
  assert.equal(await timer.count(), 0)
  assert.equal(await enable.getAttribute('aria-expanded'), 'false')
  if (process.env.LIGHT_SCREEN_DIR) await box.screenshot({path: process.env.LIGHT_SCREEN_DIR + '/Luce-Mobile.png'})
  await enable.click()
  await timer.waitFor()
  await cancel.click()
  assert.equal(await timer.count(), 0)
  assert.equal((await state()).posts.length, 0)
  await enable.click()
  await timer.waitFor()
  assert.equal(await timer.inputValue(), '0')
  assert.equal(await finish.inputValue(), 'keep')
  assert.equal(await start.getAttribute('aria-checked'), 'false')
  assert.deepEqual(await timer.locator('option').evaluateAll(options => options.map(o => o.value)), [
    '0',
    '5',
    '10',
    '30',
  ])
  assert.deepEqual(await finish.locator('option').evaluateAll(options => options.map(o => o.value)), [
    'keep',
    'off',
    'blink',
  ])
  await timer.selectOption('10')
  await start.click()
  await finish.selectOption('blink')
  assert(await save.isDisabled())
  assert.equal((await state()).posts.length, 0)
  assert(await box.evaluate(e => e.scrollWidth <= e.clientWidth + 1))
  await code.fill('wrong')
  await save.click()
  await box.getByRole('alert').waitFor()
  assert.equal((await state()).saved.idle, 0)
  await code.fill('fixture-code')
  await save.click()
  await page.waitForFunction(() => window.lightLab.saved.idle === 10)
  assert.deepEqual((await state()).posts.at(-1), {
    body: { idle: 10, start: true, finish: 'blink' },
    marker: '1',
    lan: 'fixture-code',
  })
  await page.setViewportSize({ width: 1280, height: 840 })
  await page.goto(lab.url + '#dashboard')
  await box.waitFor({state: 'detached'})
  await page.goto(lab.url + '#settings/integrations')
  await disable.waitFor()
  assert.equal(await disable.getAttribute('aria-expanded'), 'true')
  assert.equal(await timer.inputValue(), '10')
  assert.equal(await start.getAttribute('aria-checked'), 'true')
  assert.equal(await finish.inputValue(), 'blink')
  assert.equal(await code.inputValue(), '')
  if (process.env.LIGHT_SCREEN_DIR) await box.screenshot({path: process.env.LIGHT_SCREEN_DIR + '/Luce-Attiva.png'})
  await disable.click()
  assert.equal(await timer.count(), 0)
  assert.equal((await state()).saved.idle, 10)
  await cancel.click()
  assert.equal(await timer.inputValue(), '10')
  await disable.click()
  assert(await save.isDisabled())
  await code.fill('fixture-code')
  await save.click()
  await page.waitForFunction(() => window.lightLab.saved.idle === 0)
  await enable.waitFor()
  assert.equal(await code.count(),0)
  assert.deepEqual((await state()).saved, { idle: 0, start: false, finish: 'keep' })
  assert.equal((await state()).manual, 0)
  assert.equal((await state()).leaked, false)
  assert.deepEqual(errors, [])
  console.log(
    'PASS #556: offline mobile and desktop, defaults, LAN rejection, save, reopen, disable and no manual commands'
  )
} finally {
  await browser?.close()
  await lab.cleanup()
}
