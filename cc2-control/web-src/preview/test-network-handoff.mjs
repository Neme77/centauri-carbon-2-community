import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const it = JSON.parse(await readFile(new URL('../public/locales/it.json', import.meta.url), 'utf8'))
const demo = await fixture(`
const original = window.fetch
window.actions=[]
const reply=(value,status=200)=>new Response(JSON.stringify(value),{status,headers:{'Content-Type':'application/json'}})
window.fetch=async (input,opts={})=>{
  const url=typeof input==='string'? input : input.url
  const {target,phase,mode,ip}=window.test
  const old=target==='wifi'?'ethernet':'wifi'
  if(url==='/api/network/action'){
    const a=JSON.parse(opts.body)
    window.actions.push(a)
    if(a.op==='select'){window.test.phase='applying';return reply({accepted:true})}
    if(mode!=='manual')return reply({error:'Printer must be idle and cold; a network operation may already be running'},409)
    window.test.mode='worker'
    window.test.phase=a.op==='cancel'?'restoring':'saving'
    return reply({accepted:true})
  }
  if(url==='/api/network'){
    return reply({available:true,fresh:true,age_ms:0,snapshot:{route:{selected:phase==='start'?old:target},
      wireless:{},wifi:{carrier:true},ethernet:{carrier:true}}})
  }
  if(url==='/api/network/manager'){
    const m=await (await original(input,opts)).json()
    const active=!['start','idle'].includes(phase)
    Object.assign(m,{installed:true,state_valid:true,ready:true,busy:active,
      last_exit:mode==='worker'?-1:0,phase:active?phase:'idle'})
    m.config.ethernet_support=true
    m.config.ethernet.enabled=true
    if(active)m.pending={phase,interface:target,seconds:mode==='expired'?0:115,ip,
      origin:'http://'+ip+':8081/#settings/connection',token:'a'.repeat(32),actionable:mode==='manual'&&phase==='pending'}
    return reply(m)
  }
  return original(input,opts)
}
`)
const html=await readFile(path.join(demo.folder,'index.html'),'utf8')
const browser=await chromium.launch(launchOptions)
try {
  for (const target of ['ethernet','wifi']) {
    const page=await browser.newPage()
    page.setDefaultTimeout(5800)
    const errors=[]
    page.on('pageerror',e=>errors.push(e.message))
    const local='http://192.0.2.11:8081/'
    await page.route('**/*',route=>route.request().url()===local && route.request().isNavigationRequest()
      ?route.fulfill({contentType:'text/html; charset=utf-8',body:html}):route.abort())
    await page.addInitScript(target=>{window.test={target,phase:'start',mode:'worker',ip:'192.0.2.11'}},target)
    const button=k=>page.getByRole('button',{name:it[k],exact:true})
    const keep=button('network.keep_connection'),cancel=button('network.restore_previous')
    const open=page.getByRole('link',{name:new RegExp(it['network.open_connection'])})
    const switcher=button('network.switch').nth(target==='wifi'?0:1)
    const wait=page.getByText(it['network.action_pending'],{exact:true}).first()
    const actions=()=>page.evaluate(()=>window.actions)
    const next=async (phase,mode='worker',ip='192.0.2.11')=>{
      await page.evaluate(([phase,mode,ip])=>Object.assign(window.test,{phase,mode,ip}),[phase,mode,ip])
      await button('network.refresh').click()
      await page.evaluate(()=>new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r))))
    }
    const hidden=async phase=>{
      await wait.waitFor()
      for(const control of [keep,cancel,open])assert.equal(await control.count(),0,target+' '+phase)
      assert.equal(await page.getByText(it['network.confirm_connection'],{exact:true}).count(),0)
    }
    try {
      await page.goto(local+'#settings')
      await switcher.click()
      await button('common.confirm').click()
      await wait.waitFor()
      await hidden('applying')
      await next('pending')
      await hidden('pending')
      await next('saving')
      await hidden('saving')
      await next('idle','done')
      await wait.waitFor({state:'hidden'})
      assert.deepEqual(await actions(),[{op:'select',interface:target}])
      assert.ok(await switcher.isDisabled())
      await next('pending','expired')
      await hidden('expired')
      await next('pending','manual','192.0.2.12')
      await open.waitFor()
      assert.equal(await keep.count(),0)
      assert.equal(await open.getAttribute('href'),'http://192.0.2.12:8081/#settings/connection')
      assert.ok(await cancel.isEnabled())
      await next('pending','manual')
      await keep.waitFor()
      assert.equal(await open.count(),0)
      assert.ok(await cancel.isEnabled())
      const op=target==='wifi'?'cancel':'confirm'
      await (op==='cancel'?cancel:keep).click()
      await hidden(op)
      await next('idle','done')
      await wait.waitFor({state:'hidden'})
      if(op==='confirm')await page.getByText(it['network.confirmation_saved'],{exact:true}).waitFor()
      assert.deepEqual(await actions(),[{op:'select',interface:target},{op,token:'a'.repeat(32)}])
      assert.deepEqual(errors,[])
      console.log('PASS',target,'auto, expired, different address, manual',op)
    } catch(e) {
      console.error(errors,(await page.locator('body').innerText()).slice(-790),await actions())
      throw e
    } finally {await page.close()}
  }
} finally {
  await browser.close()
  await demo.cleanup()
}
