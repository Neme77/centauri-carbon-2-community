import assert from 'node:assert/strict'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const lab = await fixture(`
  (() => {
    const fallback = window.fetch
    const state = window.hostLab = { hosts: [], reads: 0, posts: [], leaked: false }
    window.fetch = (input, options = {}) => {
      const headers = new Headers(options.headers)
      const lan = headers.get('X-CC2-LAN')
      if (lan && (input !== '/api/trusted-hosts' || options.method !== 'POST')) state.leaked = true
      if (input !== '/api/trusted-hosts') return fallback(input, options)
      const reply = (data, status = 200) => Promise.resolve(new Response(JSON.stringify(data), {
        status, headers: { 'Content-Type': 'application/json' }
      }))
      if (options.method === 'POST') {
        const body = JSON.parse(options.body)
        state.posts.push({ body, marker: headers.get('X-CC2-Request'), lan })
        if (lan !== 'fixture-code') return reply({ error: 'LAN rejected' }, 401)
        if (JSON.stringify(body.previous) !== JSON.stringify(state.hosts)) return reply({ error: 'Stale' }, 409)
        state.hosts = body.hosts
      } else state.reads++
      return reply({ hosts: state.hosts })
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
  await page.goto(lab.url + '#settings/connection')
  const it = await page.evaluate(() => window.__CC2_PREVIEW_LOCALES.it)
  const title = page.locator('summary').filter({ hasText: it['settings.host_title'] })
  const names = page.locator('#trusted-host-list')
  const code = page.locator('#trusted-host-code')
  const button = key => page.getByRole('button', { name: it[key], exact: true })
  const save = button('settings.host_save')
  const state = () => page.evaluate(() => window.hostLab)
  await title.waitFor()
  assert.equal((await state()).reads, 0)
  await title.click()
  await names.waitFor()
  assert.equal(await names.inputValue(), '')
  const pair = ['centauri-carbon-2', 'centauri-carbon-2.home.arpa']
  await names.fill(pair.join('\n'))
  assert(await save.isDisabled())
  await code.fill('fixture-code')
  for (const invalid of ['a\nA', '*.home.arpa', 'http://printer', 'name:8081', '127.1', 'x..y', '-name', 'a.'.repeat(125)+'z', 'a\nb\nc\nd\ne\nf\ng\nh\ni']) {
    await names.fill(invalid)
    assert(await save.isDisabled(), invalid)
  }
  await names.fill(' Centauri-Carbon-2 \n\n' + pair[1])
  await save.click()
  await button('common.cancel').click()
  assert.equal((await state()).posts.length, 0)
  await code.fill('wrong')
  await save.click()
  await button('common.confirm').click()
  await page.getByText('LAN rejected', { exact: true }).waitFor()
  assert.equal((await state()).hosts.length, 0)
  await code.fill('fixture-code')
  await save.click()
  await button('common.confirm').click()
  await page.waitForFunction(() => window.hostLab.hosts.length === 2)
  assert.deepEqual((await state()).posts.at(-1), { body: { previous: [], hosts: pair }, marker: '1', lan: 'fixture-code' })
  await title.click()
  await names.waitFor({ state: 'detached' })
  await title.click()
  await names.waitFor()
  assert.equal(await names.inputValue(), pair.join('\n'))
  assert.equal(await code.inputValue(), '')
  await code.fill('fixture-code')
  await names.fill('')
  await save.click()
  await page.getByText(it['settings.host_clear'], { exact: true }).waitFor()
  await button('common.confirm').click()
  await page.waitForFunction(() => !window.hostLab.hosts.length)
  assert.deepEqual((await state()).posts.at(-1).body, { previous: pair, hosts: [] })
  assert.equal((await state()).leaked, false)
  assert.deepEqual(errors, [])
  console.log('PASS #555: mobile Connections, input, cancel, LAN rejection, save, reopen, clear')
} finally {
  await browser?.close()
  await lab.cleanup()
}
