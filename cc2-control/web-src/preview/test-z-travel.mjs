import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const it = JSON.parse(await readFile(new URL('../public/locales/it.json', import.meta.url), 'utf8'))
const demo = await fixture(`
const original=window.fetch
window.fetch=async (input,opts={})=>{
  const response=await original(input,opts)
  if(input!=='/api/printer')return response
  const p=await response.json()
  p.motion.z=window.zCase.z
  p.motion.homed_axes=window.zCase.axes
  return new Response(JSON.stringify(p),{headers:{'Content-Type':'application/json'}})
}
`)
const browser=await chromium.launch(launchOptions)
try {
  for (const [z,axes,up,down] of [[100,'xyz',true,true],[30,'z',false,true],[206.01,'xyz',true,false],
    [50,'z',true,true],[206,'xyz',true,true],[100,'xy',false,false],[null,'xyz',false,false]]) {
    const page=await browser.newPage()
    page.setDefaultTimeout(5000)
    await page.route(/^https?:/, r=>r.abort())
    await page.addInitScript(test=>{window.zCase=test},{z,axes})
    const errors=[]
    page.on('pageerror', e=>errors.push(e.message))
    const button=name=>page.getByRole('button',{name,exact:true})
    const negative=button(it['control.move_z_negative']),positive=button(it['control.move_z_positive'])
    try {
      await page.goto(demo.url+'#control')
      const choose=mm=>page.locator('.cc2-movement-step').getByRole('button',{name:mm+' mm',exact:true}).click()
      await choose(50)
      if(up)await negative.click()
      if(down)await positive.click()
      assert.equal(await negative.isEnabled(),up)
      assert.equal(await positive.isEnabled(),down)
      const actions=[...(up?['move:Z:-50']:[]),...(down?['move:Z:50']:[])]
      if(z===30||z===100&&axes==='xyz'){
        await choose(30)
        await negative.click()
        await positive.click()
        actions.push('move:Z:-30','move:Z:30')
      }
      assert.deepEqual(await page.evaluate(()=>window.__CC2_PREVIEW.commands),actions)
      assert.deepEqual(errors,[])
    } catch (e) {
      console.error(z,axes,errors,(await page.locator('body').innerText()).slice(0,480))
      throw e
    } finally {await page.close()}
  }
  console.log('PASS manual Z buttons, signed step, native homing and bounds')
} finally {
  await browser.close()
  await demo.cleanup()
}
