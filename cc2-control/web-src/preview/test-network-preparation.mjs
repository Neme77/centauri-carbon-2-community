import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const labels = JSON.parse(await readFile(new URL('../public/locales/it.json', import.meta.url), 'utf8'))
const demo = await fixture(`
const original = window.fetch
window.actions = []
const reply = value => new Response(JSON.stringify(value), {headers:{'Content-Type':'application/json'}})
window.fetch = async (input, options={}) => {
  const path = typeof input === 'string' ? input : input.url
  const mode = window.mode
  if (path === '/api/network/action') {
    window.actions.push(options.body)
    return reply({})
  }
  if (path === '/api/network') {
    const services = {
      camera:{count:1,pid:301,compatibility_mapped:mode !== 'unmapped'},
      printer:{count:mode === 'duplicate' ? 2 : 1,pid:402,compatibility_mapped:true},
    }
    const snapshot = {services,route:{selected:'wifi'},wireless:{},wifi:{},ethernet:{}}
    return reply({fresh:true,available:true,age_ms:mode === 'stale' ? 9000 : 0,snapshot})
  }
  if (path === '/api/network/manager') {
    const m = await (await original(input, options)).json()
    Object.assign(m,{installed:true,state_valid:true,ready:mode !== 'locked',busy:false,
      ethernet_preparation:mode === 'same' ? 'power_cycle' : mode === 'unknown' ? 'unknown' : 'restarted',
      prepared_camera:mode === 'old_pid' ? 300 : 301,prepared_printer:mode === 'missing' ? 0 : 402,
      last_exit:mode === 'same' ? 1 : -1,
      last_error:mode === 'same' ? 'ethernet_exhaust_reboot_prepared' : mode === 'error' ? 'recovery_incomplete' : ''})
    m.config.ethernet_support = mode === 'enabled'
    return reply(m)
  }
  return original(input, options)
}
`)
const browser = await chromium.launch(launchOptions)
try {
  const modes = ['same','ok','locked','stale','old_pid','unmapped','missing','duplicate','unknown','error','enabled']
  for (const mode of modes) {
    const page = await browser.newPage()
    page.setDefaultTimeout(7500)
    const errors = []
    page.on('pageerror', e => errors.push(e.message))
    await page.route(/^https?:/, route => route.abort())
    await page.addInitScript(m => { window.mode = m }, mode)
    await page.goto(demo.url + '#settings')
    const support = page.getByRole('switch', { name: labels['network.support'] })
    const hint = key => page.getByText(labels['network.' + key], { exact: true })
    try {
      await support.waitFor()
      if (mode === 'same') await hint('ethernet_exhaust_reboot_prepared').waitFor()
      else if (mode === 'ok') await hint('ethernet_ready').waitFor()
      else if (mode === 'error') await page.getByText('(recovery_incomplete)').waitFor()
      else if (mode === 'enabled') await page.locator('[role="switch"][aria-checked="true"]').first().waitFor()
      else await hint('ethernet_unconfirmed').waitFor()
      assert.equal(await hint('ethernet_exhaust_reboot_prepared').count(), Number(mode === 'same'))
      assert.equal(await hint('ethernet_ready').count(), Number(mode === 'ok'))
      assert.equal(await support.getAttribute('aria-checked'), String(mode === 'enabled'))
      assert.deepEqual(await page.evaluate(() => window.actions), [])
      assert.deepEqual(errors, [])
    } catch (e) {
      console.error(mode, errors, (await page.locator('body').innerText()).slice(-450))
      throw e
    } finally {
      await page.close()
    }
  }
  console.log('PASS', modes.join(' '), 'no network actions')
} finally {
  await browser.close()
  await demo.cleanup()
}
