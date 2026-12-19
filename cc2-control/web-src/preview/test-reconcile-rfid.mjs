import {chromium} from 'playwright'
import {fixture,launchOptions} from './fixture.mjs'
import {readFile} from 'node:fs/promises'
import {createHash} from 'node:crypto'
import assert from 'node:assert/strict'
const it=JSON.parse(await readFile('public/locales/it.json','utf8'))
const digest=createHash('sha256').update(await readFile('../web/index.html')).digest('hex')
let report={html:digest,printer_accessed:false,cases:{}}
const setup=`
window.calls=[]
window.h={installed:true,metadata_valid:false,app_binding_sha256:'',phase:-2,generation:0,busy:false,reboot_required:false,recovery_required:true,result:0,retry_required:false,activation_requested:false,rfid_isolated:true,reconcile_available:true,reconcile_pending:false}
window.reply='ready'
window.applied='reboot'
const original=window.fetch
const answer=obj=>new Response(JSON.stringify(obj),{headers:{'Content-Type':'application/json'}})
window.fetch=async (url,opt={})=>{
 if(url==='/api/rfid/lifecycle')return answer(window.h)
 if(url==='/api/rfid/lifecycle/action'){
   calls.push(opt.body)
   if(opt.body==='reconcile-check')return answer({status:reply,token:window.malformed?'':'a'.repeat(32)})
   if(opt.body==='reconcile-apply:'+'a'.repeat(32)){
      if(applied==='reboot') h.reconcile_pending=true
      return answer({status:applied})
   }
   throw Error('unexpected command')
 }
 return original(url,opt)
}
`
const browser=await chromium.launch({...launchOptions,args:['--disable-background-networking','--disable-sync','--disable-component-update','--no-first-run']})
const tests=['cancel','confirm','interrupted','history','backup','busy','malformed','collision','uncertain','pending_reload','next_boot_10','next_boot_active','mobile']
try {
 for(const name of tests){
  let extra=''
  if(['interrupted','history','backup','busy'].includes(name))extra='reply="'+name+'"'
  if(name==='malformed')extra='window.malformed=true'
  if(['collision','uncertain'].includes(name))extra='applied="'+name+'"'
  if(name==='pending_reload')extra='h.reconcile_pending=true'
  if(name.startsWith('next_boot_'))extra='Object.assign(h,{metadata_valid:true,phase:'+(name==='next_boot_10'?10:5)+',generation:10,app_binding_sha256:"b".repeat(64),reconcile_available:false,rfid_isolated:false,recovery_required:false})'
  const f=await fixture(setup+';'+extra)
  const ctx=await browser.newContext({locale:'it-IT',viewport:{width:name==='mobile'?375:1280,height:940}})
  await ctx.route(/^https?:/,route=>route.abort())
  const p=await ctx.newPage();p.setDefaultTimeout(5000)
  const errors=[];p.on('pageerror',e=>errors.push(e.message))
  console.log('CASE',name)
  try {
   await p.goto(f.url+'#settings/integrations')
   const card=p.locator('[data-canvas-firmware]');await card.waitFor()
   const button=p.locator('[data-rfid-reconcile]')
   const normal=card.getByRole('button',{name:it['rfid.install_canvas_firmware']})
   const expected=[]
   if(name.startsWith('next_boot_')){
      await (name==='next_boot_10'?normal:p.locator('[data-rfid-check]')).waitFor()
      assert.equal(await button.count(),0)
   }else if(name==='pending_reload'){
      await card.getByText(it['rfid.reconcile_reboot']).waitFor()
      assert.equal(await card.locator('button').count(),0)
   }else{
      await button.waitFor()
      assert.equal(await normal.count(),0);assert.equal(await card.locator('button').count(),1)
      assert.equal((await button.innerText()).trim(),'Riconcilia RFID')
      if(name==='mobile'){
        const b=await button.boundingBox();assert(b.x>=0&&b.x+b.width<=375)
      }else{
        await button.click();expected.push('reconcile-check')
        if(['cancel','confirm','collision','uncertain'].includes(name)){
          const modal=p.getByRole('dialog').last();await modal.waitFor()
          if(name==='cancel')await p.keyboard.press('Enter')
          else{
            await modal.getByRole('button',{name:it['rfid.reconcile'],exact:true}).click()
            expected.push('reconcile-apply:'+'a'.repeat(32))
          }
          await modal.waitFor({state:'detached'})
        }
        let key={cancel:'hint',confirm:'reboot',interrupted:'interrupted',busy:'busy',backup:'backup',uncertain:'uncertain'}[name]||'hold'
        await card.getByText(it['rfid.reconcile_'+key]).waitFor()
        if(['uncertain','confirm'].includes(name))assert.equal(await card.locator('button').count(),0)
      }
   }
   assert.deepEqual(await p.evaluate(()=>window.calls),expected)
   assert.deepEqual(errors,[])
   report.cases[name]={passed:true,commands:expected.map(c=>c.split(':')[0])}
  } catch(e){console.error(errors,await p.locator('[data-canvas-firmware]').innerText({timeout:800}).catch(()=>''));throw e}
  finally{await ctx.close();await f.cleanup()}
 }
 report.status='OFFLINE_UI_RECONCILE_ONLY_PASSED'
 console.log(report.status)
} finally {await browser.close()}
