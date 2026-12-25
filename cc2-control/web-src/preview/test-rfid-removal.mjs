/* Local file fixture. The device API and the archive response are simulated. */
import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const isolated = {
  installed: true, metadata_valid: false, app_binding_sha256: '', phase: -2, generation: 0,
  busy: false, reboot_required: false, recovery_required: true, result: 0, retry_required: false,
  activation_requested: false, physical_flash_readback: false, rfid_isolated: true, flash_on_boot: false,
  reconcile_available: true, reconcile_pending: false, rfid_channel_fault: false
}
const token = 'c'.repeat(32)
const setup = (kind, lang) => [
  "window.calls=[];window.h=" + JSON.stringify(isolated),
  "window.kind=" + JSON.stringify(kind),
  "window.__CC2_PREVIEW.preferences.language=" + JSON.stringify(lang),
  String.raw`
    const get=window.fetch
    const reply=obj=>new Response(JSON.stringify(obj),{headers:{'Content-Type':'application/json'}})
    window.fetch=async (url,opt={})=>{
      if(url==='/api/rfid/lifecycle') return reply(h)
      if(url==='/api/rfid/lifecycle/action'){
        calls.push(opt.body)
        if(opt.body==='reconcile-check'){
          const status=kind==='profile'?'profile':'removal_ready'
          return reply({status,token:kind==='malformed'?'': 'c'.repeat(32)})
        }
        if(opt.body==='reconcile-archive:'+'c'.repeat(32)){
          if(kind==='disconnect')throw Error('offline')
          if(kind==='expired')return reply({status:'changed'})
          h.reconcile_pending=true
          return reply({status:'reboot'})
        }
        throw Error('Unexpected action')
      }
      return get(url,opt)
    }
  `
].join(';\n')
const browser = await chromium.launch({...launchOptions,args:['--disable-background-networking','--disable-sync','--disable-component-update','--no-first-run']})
try {
  for (const kind of ['cancel','archive','expired','disconnect','malformed','profile','navigate','changed']) {
    const lang = kind==='archive'||kind==='cancel' ? 'it' : 'en'
    const dict=JSON.parse(await readFile('public/locales/'+lang+'.json','utf8'))
    const f=await fixture(setup(kind,lang))
    const ctx=await browser.newContext({locale:lang,viewport:{width:kind==='archive'?375:1200,height:875}})
    const external=[]
    await ctx.route(/^https?:/,route=>{external.push(route.request().url());return route.abort()})
    const p=await ctx.newPage()
    p.setDefaultTimeout(4500)
    const errors=[]
    p.on('pageerror',e=>errors.push(e.message))
    const card=p.locator('[data-canvas-firmware]')
    const btn=card.locator('[data-rfid-reconcile]')
    const prompt=p.locator('[data-confirm-text]')
    const expected=['reconcile-check']
    try{
      await p.goto(f.url+'#settings/integrations')
      await btn.waitFor()
      assert.deepEqual(await p.evaluate(()=>calls),[])
      await btn.click()
      if(kind==='profile'||kind==='malformed'){
        await card.getByText(dict['rfid.reconcile_hold'],{exact:false}).first().waitFor()
        if(kind==='profile')await card.getByText(dict['rfid.reconcile_code'].replace('{code}','PROFILE')).waitFor()
        assert.equal(await prompt.count(),0)
      } else {
        await prompt.waitFor()
        assert.equal(await prompt.innerText(),dict['rfid.reconcile_removal_confirm'])
        const yes=p.getByRole('button',{name:dict['rfid.reconcile_archive'],exact:true})
        const cancel=p.getByRole('button',{name:dict['common.cancel'],exact:true})
        assert.equal(await cancel.evaluate(el=>el===document.activeElement),true)
        const box=await yes.boundingBox()
        assert(box.x>=0 && box.x+box.width<=p.viewportSize().width+1)
        if(kind==='cancel')await p.keyboard.press('Enter')
        else {
          if(kind==='navigate'){
            await p.evaluate(()=>{location.hash='#settings/appearance'})
            await card.waitFor({state:'detached'})
          }
          if(kind==='changed'){
            await p.evaluate(()=>{h.reconcile_pending=true})
            await card.getByText(dict['rfid.reconcile_reboot']).waitFor()
          }
          if(await yes.count())await yes.click()
          if(!['navigate','changed'].includes(kind))expected.push('reconcile-archive:'+token)
        }
        await prompt.waitFor({state:'detached'})
        if(kind!=='navigate'){
          const after={cancel:'hint',archive:'reboot',changed:'reboot',expired:'busy',disconnect:'uncertain'}[kind]
          await card.getByText(dict['rfid.reconcile_'+after]).waitFor()
          if(['archive','disconnect','changed'].includes(kind))assert.equal(await btn.count(),0)
        }
      }
      assert.deepEqual(await p.evaluate(()=>calls),expected)
      assert.deepEqual(external,[])
      assert.deepEqual(errors,[])
      console.log('REMOVAL_UI_OK',kind)
    } catch(e) {
      console.error(kind,await card.innerText({timeout:300}).catch(()=>''),errors)
      throw e
    } finally {await ctx.close();await f.cleanup()}
  }
} finally {await browser.close()}
