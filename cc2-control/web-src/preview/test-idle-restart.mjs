import {chromium} from 'playwright'
import {fixture,launchOptions} from './fixture.mjs'
import {readFile, writeFile} from 'node:fs/promises'
import {createHash} from 'node:crypto'
import assert from 'node:assert/strict'
import path from 'node:path'
const D=process.env.CC2_REVIEW
const report={web:createHash('sha256').update(await readFile('../web/index.html')).digest('hex'),offline:true,cases:[],layout:[]}
const save=async()=>{if(D)await writeFile(path.join(D,'restart-ui.json'),JSON.stringify(report,null,2))}
const setup=`
window.writes=[];window.flags={}
const local=window.fetch
const json=(v,status=200)=>new Response(JSON.stringify(v),{headers:{'Content-Type':'application/json'},status})
window.fetch=async (url,opt={})=>{
 if(url==='/api/printer'){
   const d=await (await local(url,opt)).json()
   if(flags.hot)d.extruder.temperature=72
   if(flags.heat)d.heater_bed.target=60
   if(flags.moving)d.tuning.live_velocity=5
   if(flags.old)d.last_message_age=50
   if(flags.emergency)d.recovery.available=true
   if(flags.pending)d.recovery.reboot_pending=true
   if(flags.paused)d.print.state='paused'
   return json(d)
 }
 if(String(url).startsWith('/api/recovery/')){
   writes.push([url,opt.body])
   if(opt.body==='ARM_IDLE_REBOOT')return flags.deny?json({error:'busy'},409):json({token:'a'.repeat(32),expires_in:30})
   flags.pending=true
   return json({accepted:true,reboot_pending:true},202)
 }
 return local(url,opt)
}
`
const b=await chromium.launch({...launchOptions,args:['--disable-background-networking','--disable-sync','--no-first-run']})
const tests=[]
const test=(key,fn,init='')=>tests.push({key,fn,init})
const arm='[data-restart-arm]',restart='[data-restart-button]'
const activate=async p=>{
  await p.locator(arm).click()
  await p.locator(arm+'[aria-checked=true]').waitFor()
}
const modal=async p=>{
 await p.locator(restart).click()
 await p.waitForFunction(()=>document.activeElement?.closest('[role=dialog]')&&document.activeElement.textContent.trim()==='Annulla')
 return p.getByRole('dialog').last()
}
const expected=['/api/recovery/idle-reboot','ARM_IDLE_REBOOT']
test('layout_and_off_by_default',async p=>{
 assert(await p.locator(restart).isDisabled())
 for(const [width,height] of [[1440,900],[1280,800],[1024,768],[920,600],[768,1024],[390,844],[360,740],[320,640],[800,430]]){
   await p.setViewportSize({width,height})
   await p.evaluate(()=>new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r))))
   const boxes=await p.evaluate(()=>['.cc2-emergency-stop','[data-restart-button]','[data-restart-arm]'].map(sel=>{
     const {x,y,width,height}=document.querySelector(sel).getBoundingClientRect()
     return {x,y,width,height}
   }))
   const [e,r,a]=boxes
   report.layout.push({width,height,boxes})
   if(D&&[1440,390,320,920].includes(width))await p.locator('.cc2-topbar').screenshot({path:path.join(D,'header-'+width+'.png')})
   assert(e.x>0&&e.width>=42&&e.x+e.width<=r.x+1&&r.x+r.width<=a.x+1&&a.x+a.width<=width&&Math.abs(a.y+a.height/2-e.y-e.height/2)<2,JSON.stringify({width,boxes}))
 }
 return []
})
test('on_off_never_reboots',async p=>{
 await activate(p)
 if(D)await p.locator('.cc2-topbar').screenshot({path:path.join(D,'header-on.png')})
 await p.locator(arm).click()
 assert(await p.locator(restart).isDisabled())
 return [expected]
})
test('cancel_drops_ticket',async p=>{
 await activate(p);await modal(p);await p.keyboard.press('Enter')
 await p.locator(arm+'[aria-checked=false]').waitFor()
 assert(await p.locator(restart).isDisabled())
 return [expected]
})
test('confirm_ordinary_once',async p=>{
 await activate(p);const m=await modal(p)
 assert((await m.textContent()).includes('adesso'))
 await m.getByText('Conferma',{exact:true}).click()
 await p.waitForFunction(()=>writes.length===2)
 assert(await p.locator(restart).isDisabled())
 return [expected,['/api/recovery/idle-reboot','REBOOT_IDLE:'+'a'.repeat(32)]]
})
test('printing_while_dialog_open',async p=>{
 await activate(p);const m=await modal(p)
 await p.evaluate(()=>window.__CC2_PREVIEW.status=2)
 await p.locator(arm+'[aria-checked=false]').waitFor()
 await m.getByText('Conferma',{exact:true}).click()
 await m.waitFor({state:'detached'})
 return [expected]
})
test('expired_before_confirmation',async p=>{
 await activate(p);const m=await modal(p)
 await p.evaluate(()=>{const t=performance.now();performance.now=()=>t+31000})
 await m.getByText('Conferma',{exact:true}).click()
 await m.waitFor({state:'detached'})
 return [expected]
})
test('arm_refused',async p=>{
 await p.locator(arm).click()
 await p.waitForFunction(()=>writes.length===1&&!document.querySelector('[data-restart-arm]').disabled)
 assert(await p.locator(restart).isDisabled())
 return [expected]
},'flags.deny=true')
test('emergency_recovery_separate',async p=>{
 assert.equal(await p.locator(arm).count(),0)
 const m=await modal(p)
 assert((await m.textContent()).includes('emergenza'))
 await m.getByText('Conferma',{exact:true}).click()
 await p.waitForFunction(()=>writes.length===1)
 return [['/api/recovery/reboot','REBOOT_AFTER_EMERGENCY']]
},'flags.emergency=true;flags.hot=true;__CC2_PREVIEW.status=14')
for(const key of ['hot','heat','moving','old','pending','paused','offline','printing']){
 test('disabled_'+key,async p=>{
   assert(await p.locator(restart).isDisabled()&&await p.locator(arm).isDisabled())
   return []
 },key==='offline'?'__CC2_PREVIEW.connected=false':key==='printing'?'__CC2_PREVIEW.status=2':'flags.'+key+'=true')
}
try{
 for(const {key,fn,init} of tests){
   if(process.env.CC2_ONLY&&!new RegExp(process.env.CC2_ONLY).test(key))continue
   const demo=await fixture(setup+'\n;'+init)
   const ctx=await b.newContext({offline:true,serviceWorkers:'block',viewport:{width:1440,height:900}})
   await ctx.route(/^https?:/,r=>r.abort())
   const p=await ctx.newPage();p.setDefaultTimeout(7500)
   const errors=[]
   p.on('pageerror',err=>errors.push(err.message))
   try{
     await p.goto(demo.url+'#dashboard')
     await p.locator(restart).waitFor()
     await p.waitForFunction(()=>window.__CC2_PREVIEW&&document.querySelector('main')?.textContent.length>20)
     await p.evaluate(()=>new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r))))
     const cmds=await fn(p)
     assert.deepEqual(await p.evaluate(()=>window.writes),cmds)
     assert.deepEqual(errors,[])
     report.cases.push(key)
     await save()
     console.log('PASS',key)
   }catch(e){console.error(key,errors,await p.locator('.cc2-topbar').innerText());throw e}
   finally{await ctx.close();await demo.cleanup()}
 }
 report.complete=report.cases.length===tests.length;await save()
}finally{await b.close()}
