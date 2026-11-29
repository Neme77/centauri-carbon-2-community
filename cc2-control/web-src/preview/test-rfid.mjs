import { chromium } from 'playwright'
import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'
import { fixture, launchOptions } from './fixture.mjs'
const labels=JSON.parse(await readFile(new URL('../public/locales/it.json',import.meta.url),'utf8'))
const setup = `
window.__RFID={installed:true,ready:true,busy:false,armed:false,state:'idle',generation:0,preview:null,actions:[]};
window.__RFID_NATIVE={installed:false,metadata_valid:false,phase:-1,busy:false,reboot_required:false,recovery_required:false,retry_required:false,actions:[]};
if(sessionStorage.getItem('rfid-reboot-fixture'))Object.assign(window.__RFID_NATIVE,{installed:true,metadata_valid:true,phase:1,reboot_required:true});
const originalFetch=window.fetch;
window.fetch=async function(input,options={}) {
 const url=typeof input==='string'?input:input.url;
 if(url==='/api/rfid')return new Response(JSON.stringify(window.__RFID),{headers:{'Content-Type':'application/json'}});
 if(url==='/api/rfid/lifecycle')return new Response(JSON.stringify(window.__RFID_NATIVE),{headers:{'Content-Type':'application/json'}});
 if(url==='/api/rfid/lifecycle/action'){
  window.__RFID_NATIVE.actions.push(options.body);window.__RFID_NATIVE.busy=true;
  return new Response('{"accepted":true}',{headers:{'Content-Type':'application/json'}});
 }
 if(url==='/api/rfid/action'){
  const r=window.__RFID,action=options.body;r.actions.push(action);
  if(action==='scan'){r.generation++;r.busy=true;r.armed=false;r.state='scanning';r.preview=null;}
  if(action==='cancel'){r.busy=false;r.state='cancelled';r.preview=null;}
  if(action.startsWith('apply:')){r.preview=null;r.state='submitted';}
  return new Response('{"accepted":true}',{headers:{'Content-Type':'application/json'}});
 }
 return originalFetch(input,options);
};
window.__RFID_PREVIEW={uid:'1122334455667788',brand:'Anycubic',material:'PETG',sku:'AHPELG-102',color:'#78D64B',diameter:1.75,nozzle_min:230,nozzle_max:250,bed_min:60,bed_max:70,weight:null,remaining:null};
`
const demo=await fixture(setup)
const browser=await chromium.launch(launchOptions)
try {
 const page=await browser.newPage({viewport:{width:1280,height:1000}})
 await page.goto(demo.url+'#canvas')
 await page.locator('[data-rfid-toggle]').waitFor()
 assert.equal(await page.locator('[data-rfid-toggle]').getAttribute('aria-expanded'),'false')
 assert.equal(await page.locator('[data-rfid-start]').isVisible(),false)
 await page.locator('[data-rfid-toggle]').click()
 await page.locator('[data-rfid-start]').click()
 assert.deepEqual(await page.evaluate(()=>window.__RFID.actions),['scan'])
 await page.waitForFunction(()=>document.querySelector('[data-rfid-state]').textContent.includes('Preparazione'))
 await page.evaluate(()=>{window.__RFID.armed=true})
 await page.waitForFunction(()=>document.querySelector('[data-rfid-state]').textContent.includes('60 secondi'))
 await page.evaluate(()=>Object.assign(window.__RFID,{busy:false,state:'preview',preview:window.__RFID_PREVIEW}))
 await page.locator('[data-rfid-preview]').waitFor()
 await page.locator('[data-rfid-toggle]').click()
 assert.equal(await page.locator('[data-rfid-preview]').isVisible(),false)
 await page.locator('[data-rfid-toggle]').click()
 assert((await page.locator('[data-rfid-preview]').textContent()).includes('PETG'))
 assert(await page.locator('[data-rfid-apply]').isDisabled())
 await page.locator('[data-rfid-slot]').selectOption('2')
 await page.locator('[data-rfid-apply]').click()
 await page.getByRole('button',{name:'Annulla',exact:true}).last().click()
 assert.deepEqual(await page.evaluate(()=>window.__RFID.actions),['scan'])
 await page.screenshot({path:demo.folder+'/rfid-preview.png',fullPage:true})
 await page.locator('[data-rfid-apply]').click()
 await page.getByRole('button',{name:'Conferma',exact:true}).click()
 await page.waitForFunction(()=>window.__RFID.actions.length===2)
 assert.deepEqual(await page.evaluate(()=>window.__RFID.actions),['scan','apply:1:2'])
 await page.waitForFunction(()=>!document.querySelector('[data-rfid-preview]'))
 await page.evaluate(()=>Object.assign(window.__CC2_PREVIEW.trays[2],{filament_type:'PETG',filament_color:'#78D64B',status:0}))
 await page.waitForFunction(()=>document.querySelector('[data-rfid-metadata]')?.textContent.includes('Riportati'))
 await page.waitForFunction(()=>document.querySelector('[data-rfid-presence]')?.textContent.includes('Non rilevato'))
 await page.evaluate(()=>{window.__CC2_PREVIEW.trays[2].status=1})
 await page.waitForFunction(()=>document.querySelector('[data-rfid-presence]')?.textContent.includes('Rilevato'))
 await page.locator('[data-rfid-start]').click()
 await page.locator('[data-rfid-cancel]').click()
 await page.waitForFunction(()=>!window.__RFID.busy)
 await page.evaluate(()=>{Object.assign(window.__RFID,{ready:false,reason:'nozzle_hot',state:'state_changed',preview:null});window.__CC2_PREVIEW.status=2})
 await page.waitForFunction(()=>document.querySelector('[data-rfid-start]').disabled)
 await page.waitForFunction(()=>document.querySelector('[data-rfid-blocked]')?.textContent.includes('50 °C'))
 await page.evaluate(()=>{window.__RFID.error='operation_locked'})
 await page.waitForFunction(()=>document.querySelector('[data-rfid-error]')?.textContent.includes('operation_locked'))
 await page.evaluate(()=>{
  window.__CC2_PREVIEW.status=1;
  Object.assign(window.__RFID_NATIVE,{installed:true,metadata_valid:true,phase:1,reboot_required:true});
 })
 const notice=page.locator('[data-rfid-reboot]')
 await notice.waitFor()
 await page.evaluate(()=>sessionStorage.setItem('rfid-reboot-fixture','1'))
 await page.reload()
 await notice.waitFor()
 assert((await notice.textContent()).includes('riavvio completo'))
 assert.equal(await page.locator('[data-canvas-firmware]').count(),0)
 await page.evaluate(()=>{
  window.__CC2_PREVIEW.connected=false;
  window.location.hash='dashboard';
  Object.assign(window.__RFID_NATIVE,{phase:4,reboot_required:true,busy:true});
 })
 await page.waitForFunction(()=>document.querySelector('.cc2-page-content')?.classList.contains('opacity-50'))
 await notice.waitFor({state:'detached'})
 await page.evaluate(()=>{window.__RFID_NATIVE.busy=false})
 await notice.waitFor()
 assert((await notice.textContent()).includes('secondo riavvio completo'))
 assert.equal(await notice.evaluate(el=>!!el.closest('.opacity-50')),false)
 assert.equal(await page.locator('[data-rfid-scan]').count(),0)
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{phase:5,reboot_required:false}))
 await notice.waitFor({state:'detached'})
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{phase:7,reboot_required:true}))
 await notice.waitFor()
 assert((await notice.textContent()).includes('firmware Canvas originale completato'))
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{phase:8,reboot_required:false}))
 await notice.waitFor({state:'detached'})
 await page.evaluate(()=>{
  window.__CC2_PREVIEW.connected=true;
  window.location.hash='settings/integrations';
  Object.assign(window.__RFID_NATIVE,{phase:-1,busy:false});
 })
 const firmware=page.locator('[data-canvas-firmware]')
 const install=firmware.getByRole('button',{name:labels['rfid.install_canvas_firmware'],exact:true})
 await install.click()
 // Activation has its own warning: what it blocks, with Cancel focused.
 const activation=page.getByRole('dialog').last()
 await activation.waitFor()
 assert.equal((await activation.locator('p').first().textContent()).trim(),labels['rfid.lifecycle_activate_confirm'])
 // The dialog moves the focus after it opens: wait for it to land on Cancel (times out otherwise).
 await page.waitForFunction(()=>document.activeElement?.closest('[role=dialog]')&&document.activeElement.textContent.trim()==='Annulla',null,{timeout:5000})
 await page.keyboard.press('Enter')
 await activation.waitFor({state:'detached'})
 assert.deepEqual(await page.evaluate(()=>window.__RFID_NATIVE.actions),[])
 for(const [phase,label,action,result=0] of [
  [-1,'rfid.install_canvas_firmware','activate'],
  [1,'rfid.lifecycle_continue_validation','resume'],
  [2,'rfid.lifecycle_continue_validation','resume'],
  [2,'rfid.lifecycle_resume','resume',1],
  [5,'rfid.lifecycle_restore','restore'],
  [8,'rfid.lifecycle_remove','remove'],
 ]){
  await page.evaluate(({phase,result})=>Object.assign(window.__RFID_NATIVE,{phase,result,busy:false,retry_required:phase===1||phase===2}),{phase,result})
  const button=firmware.getByRole('button',{name:labels[label],exact:true})
  if(phase===1||phase===2)
   await firmware.getByRole('status').getByText(
    labels[result===1?'rfid.lifecycle_action_failed':'rfid.lifecycle_validation_ready'],{exact:true}).waitFor()
  const count=await page.evaluate(()=>window.__RFID_NATIVE.actions.length)
  await button.click()
  // Each action keeps its own prompt; only the activation is a warning with Cancel focused.
  const prompt=page.getByRole('dialog').last()
  const confirm={activate:'rfid.lifecycle_activate_confirm',restore:'rfid.lifecycle_restore_confirm',remove:'rfid.lifecycle_remove_confirm'}[action]
   ||(label==='rfid.lifecycle_continue_validation'?'rfid.lifecycle_validation_confirm':'rfid.lifecycle_confirm')
  assert.equal((await prompt.locator('p').first().textContent()).trim(),labels[confirm])
  await page.waitForFunction(name=>document.activeElement?.closest('[role=dialog]')&&document.activeElement.textContent.trim()===name,action==='activate'?'Annulla':'Conferma',{timeout:5000})
  await page.getByRole('button',{name:'Conferma',exact:true}).click()
  await page.waitForFunction(({action,count})=>window.__RFID_NATIVE.actions.length===count+1&&
   window.__RFID_NATIVE.actions.at(-1)===action,{action,count})
 }

 const cancel=firmware.getByRole('button',{name:labels['rfid.lifecycle_cancel'],exact:true})
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{phase:1,busy:false,reboot_required:true,cancel_generation:'',result:0}))
 await notice.waitFor()
 assert.equal(await cancel.count(),0)
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{cancel_generation:'9007199254740993',busy:true}))
 await cancel.waitFor()
 assert.equal(await cancel.isEnabled(),false)
 await page.evaluate(()=>{window.__RFID_NATIVE.busy=false})
 const actionCount=await page.evaluate(()=>window.__RFID_NATIVE.actions.length)
 await cancel.click()
 const abortDialog=page.getByRole('dialog').last()
 assert.equal((await abortDialog.locator('p').first().textContent()).trim(),labels['rfid.lifecycle_cancel_confirm'])
 await page.waitForFunction(()=>document.activeElement?.closest('[role=dialog]')&&document.activeElement.textContent.trim()==='Annulla',null,{timeout:5000})
 await page.keyboard.press('Enter')
 await abortDialog.waitFor({state:'detached'})
 assert.equal(await page.evaluate(()=>window.__RFID_NATIVE.actions.length),actionCount)
 await cancel.click()
 await page.getByRole('button',{name:'Conferma',exact:true}).click()
 await page.waitForFunction(()=>window.__RFID_NATIVE.actions.at(-1)==='cancel:9007199254740993')
 const restoreFailure=page.locator('[data-rfid-host-restore-failed]')
 const retry=firmware.getByRole('button',{name:labels['rfid.lifecycle_remove'],exact:true})
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{phase:9,busy:false,cancel_generation:'',result:1}))
 await cancel.waitFor({state:'detached'})
 await restoreFailure.getByText(labels['rfid.lifecycle_host_restore_failed'],{exact:true}).waitFor()
 await firmware.getByRole('status').getByText(labels['rfid.lifecycle_host_restore_failed'],{exact:true}).waitFor()
 await notice.waitFor({state:'detached'})
 await retry.waitFor()
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{host_restore_blocked:true,result:0}))
 await retry.waitFor({state:'detached'})
 assert.equal(await restoreFailure.isVisible(),true)
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{host_restore_blocked:false,result:1}))
 await retry.click()
 await page.getByRole('button',{name:'Conferma',exact:true}).click()
 await page.waitForFunction(expected=>window.__RFID_NATIVE.actions.at(-1)==='remove'&&window.__RFID_NATIVE.actions.length===expected,actionCount+2)
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{busy:false,result:0}))
 await restoreFailure.waitFor({state:'detached'})
 await notice.getByText(labels['rfid.lifecycle_host_reboot'],{exact:true}).waitFor()
 // The optional trace contains real HTTP responses from the restarted Linux panel.
 const restartStates=process.env.CC2_RFID_RESTART_EVIDENCE
  ? JSON.parse(await readFile(process.env.CC2_RFID_RESTART_EVIDENCE,'utf8'))
  : [
   {phase:9,result:0,busy:false,reboot_required:false,host_restore_incomplete:true,host_restore_blocked:false},
   {phase:9,result:0,busy:false,reboot_required:true,host_restore_incomplete:false,host_restore_blocked:false},
  ]
 await page.evaluate(state=>Object.assign(window.__RFID_NATIVE,state),restartStates[0])
 await restoreFailure.waitFor()
 await notice.waitFor({state:'detached'})
 await retry.waitFor()
 await page.evaluate(state=>Object.assign(window.__RFID_NATIVE,state),restartStates[1])
 await restoreFailure.waitFor({state:'detached'})
 await notice.getByText(labels['rfid.lifecycle_host_reboot'],{exact:true}).waitFor()
 await retry.waitFor({state:'detached'})
 await page.evaluate(()=>Object.assign(window.__RFID_NATIVE,{phase:10,reboot_required:false}))
 await notice.waitFor({state:'detached'})
 await install.waitFor()

 console.log('PASS RFID browser controls: scan/assignment/cancel guards, collapsed and reload-persistent reboot notice, explicit activation confirmation, phase-nine failure, retained barrier and retry.')
} finally {await browser.close();await demo.cleanup()}
