import {fixture,launchOptions} from './fixture.mjs'
import {chromium} from 'playwright'
import assert from 'node:assert/strict'
import {readFile} from 'node:fs/promises'
const en=JSON.parse(await readFile('public/locales/en.json','utf8'))
const f=await fixture(String.raw`
window.__CC2_PREVIEW.preferences.language="en"
window.posts=[]
const original = window.fetch
const respond=v=>new Response(JSON.stringify(v),{headers:{'Content-Type':'application/json'}})
window.fetch=async (u,o={})=>{
 if(u==='/api/rfid/lifecycle')return respond({installed:true,metadata_valid:false,phase:-2,generation:0,busy:false,reboot_required:false,recovery_required:true,rfid_isolated:true,reconcile_available:true,reconcile_pending:false,rfid_channel_fault:false})
 if (o.method==='POST'||o.method==='PUT') posts.push([u,o.method,o.body])
 if (u==='/api/rfid/lifecycle/action' && o.body==='reconcile-check')return respond({status:'removal_ready',token:'a'.repeat(32)})
 if(u==='/api/appearance'||u==='/api/appearance/themes')return respond({})
 if(u==='/i18n/en.json')return respond({})
 return original(u,o)
}
`)
const browser=await chromium.launch({...launchOptions,args:['--disable-background-networking','--disable-sync','--disable-component-update','--no-first-run']})
try{
 const ctx=await browser.newContext({locale:'en',offline:true,viewport:{width:1280,height:940}})
 const ext=[],errors=[]
 await ctx.route(/^https?:/,r=>{ext.push(r.request().url());return r.abort()})
 const p=await ctx.newPage()
 p.setDefaultTimeout(4500)
 p.on('pageerror',e=>errors.push(e.message))
 await p.goto(f.url+'#appearance/themes')
 await p.getByRole('button',{name:'Original ELEGOO',exact:true}).click()
 const dialog=p.getByRole('dialog')
 await dialog.getByRole('heading',{name:'New theme',exact:true}).waitFor()
 await dialog.getByRole('button',{name:'Save theme',exact:true}).click()
 await dialog.waitFor({state:'hidden'})
 const edits=await p.evaluate(()=>posts.filter(x=>x[0]==='/api/appearance/themes'))
 assert.equal(edits.length,1)
 assert.equal(JSON.parse(edits[0][2]).theme.id,'custom-original-elegoo')
 await p.evaluate(()=>{location.hash='#settings/integrations'})
 await p.locator('[data-rfid-reconcile]').click()
 const prompt=p.locator('[data-confirm-text]')
 await prompt.waitFor()
 assert.equal(await prompt.innerText(),en['rfid.reconcile_removal_confirm'])
 await p.getByRole('button',{name:'Cancel',exact:true}).click()
 await prompt.waitFor({state:'detached'})
 assert.deepEqual(await p.evaluate(()=>posts.filter(x=>x[0].includes('rfid')||x[0].includes('plates'))),[['/api/rfid/lifecycle/action','POST','reconcile-check']])
 assert.deepEqual(ext,[])
 assert.deepEqual(errors,[])
 console.log('PASS FULL 1.2.40 suggested theme created while isolated, phase 9 prompt unchanged, no marker archive or plate writes')
}finally{await browser.close();await f.cleanup()}