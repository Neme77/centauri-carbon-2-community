import assert from 'node:assert/strict'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const lab = await fixture(`
  const fallback = window.fetch
  window.writes = []
  window.fetch = (input, options={}) => {
    if (input === '/api/experiments') {
      if (options.method === 'POST') window.writes.push(options.body)
      return Promise.resolve(new Response(JSON.stringify({
        schema:1, editable:true, ready:true, native_popups_supported:true, native_popups_editable:true,
        prepare_dimmed:true
      }), {headers:{'Content-Type':'application/json'}}))
    }
    return fallback(input,options)
  }
`)
let browser
try {
  browser = await chromium.launch(launchOptions)
  const page = await browser.newPage({ offline: true, serviceWorkers: 'block' })
  page.setDefaultTimeout(5000)
  await page.goto(lab.url + '#settings/integrations')
  await page.locator('[data-auto-light]').waitFor()
  assert.equal(await page.locator('#prepare-lan').count(), 0)
  assert.equal(await page.getByText('Mostra i comandi di movimento attenuati').count(),0)
  assert.deepEqual(await page.evaluate(()=>window.writes), [])
  console.log('PASS Prepare runs without a browser control or writes from the settings page')
} finally {
  await browser?.close()
  await lab.cleanup()
}
