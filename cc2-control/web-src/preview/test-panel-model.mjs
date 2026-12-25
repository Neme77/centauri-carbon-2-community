// Production HTML with all requests handled in memory, no connected printer.
import assert from 'node:assert/strict'
import { chromium } from 'playwright'
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
const root=fileURLToPath(new URL('../../web/',import.meta.url))
const pageHtml=await readFile(path.join(root,'index.html'))
const dictionary=JSON.parse(await readFile(path.join(root,'locales/en.json'),'utf8'))
const base='https://github.com/Neme77/centauri-carbon-2-community/releases/download/example/'
const url=(m,v)=>base+m.toUpperCase()+'_Control_'+v+'_R426_Panel_Update.cc2update'
const entry=(m,v='1.2.41')=>({firmware:'4.5',from:'1.2.40',version:v,channel:'stable-r426-'+m,url:url(m,v),notes:'Only for '+m,size:11000000})
const browser=await chromium.launch({headless:true,...(process.env.CC2_BROWSER_PATH?{executablePath:process.env.CC2_BROWSER_PATH}:{})})
try {
 for (const [model,mode] of [['cc2','valid'],['cc2l','valid'],['','unknown'],['cc2l','stale'],['cc2','expired'],['cc2','duplicate']]) {
  const page=await browser.newPage({locale:'en',serviceWorkers:'block'})
  page.setDefaultTimeout(5200)
  const candidate=entry(model)
  const other=entry(model==='cc2'?'cc2l':'cc2','1.3.92')
  const rows=[other,{...entry('cc2','1.4.0'),channel:'stable'}, {...entry(model,'1.2.98'),from:'1.2.37'},
      {...entry(model,'1.6.1'),url:url(model==='cc2'?'cc2l':'cc2','1.6.1')},entry(model,'1.2.40'),candidate]
  if(mode==='duplicate')rows.push(candidate)
  const catalog={schema:1,expires:Math.floor(Date.now()/1000)+(mode==='expired'?-5:3600),releases:rows}
  let fetched=0, verified=0, cache={schema:1,expires:0,releases:[]}
  const actions=[], errors=[]
  page.on('pageerror',err=>errors.push(err.message.slice(0,100)))
  const status={model:mode==='stale'?undefined:model,installed:'1.2.40',firmware:'4.5',enabled:true,ready:true,busy:false,job:'',phase:'none',version:''}
  await page.route('**/*',async r=>{
    const req=r.request(), u=new URL(req.url()), p=u.pathname
    if(u.hostname==='raw.githubusercontent.com' && p.endsWith('/update-channel.cc2catalog')){
      fetched++
      return r.fulfill({body:'mock catalog',headers:{'Access-Control-Allow-Origin':'*'}})
    }
    if(u.hostname!=='test.invalid')return r.abort()
    if(p==='/')return r.fulfill({body:pageHtml,contentType:'text/html'})
    if(p==='/i18n/en.json')return r.fulfill({json:dictionary})
    if(p==='/api/preferences')return r.fulfill({json:{language:'en',theme:'dark'}})
    if(p==='/api/health')return r.fulfill({json:{version:status.installed,mqtt_connected:true,mqtt_registered:true,snapshot_received:true}})
    if(p==='/api/app-update/status')return r.fulfill({json:status})
    if(p==='/api/app-update/catalog'){
      if(req.method()==='POST'){verified++;cache=catalog}
      return r.fulfill({json:cache})
    }
    if(p.startsWith('/api/app-update/')){
      actions.push([p,req.postData(),req.headers()['x-cc2-lan']])
      return r.fulfill({json:{verified:true}})
    }
    return r.fulfill({status:404,json:{error:'No simulation for this resource'}})
  })
  try {
    await page.goto('http://test.invalid/#settings/updates')
    const bell=page.locator('[data-update-notice]'), dot=page.locator('[data-update-dot]')
    await bell.waitFor()
    await page.getByRole('button',{name:'Download and verify',exact:true}).waitFor()
    const download=page.getByRole('button',{name:'Download and verify',exact:true})
    if(mode==='valid'){
      await dot.waitFor()
      await page.locator('[data-panel-model="'+model+'"]').waitFor()
      await page.getByText('Only for '+model,{exact:true}).waitFor()
      await bell.click()
      await page.getByRole('dialog').getByText('CC2 Control 1.2.41 available',{exact:true}).waitFor()
      await page.getByRole('button',{name:'Open updates',exact:true}).click()
      assert.deepEqual(actions,[])
      await page.getByLabel('LAN Access Code',{exact:true}).fill('test-confirmation')
      await download.click()
      assert.deepEqual(actions,[])
      await Promise.all([page.waitForResponse(r=>r.url().endsWith('/api/app-update/download')),
        page.getByRole('dialog').getByRole('button',{name:'Confirm',exact:true}).click()])
      assert.deepEqual(actions,[['/api/app-update/download',candidate.url,'test-confirmation']])
    } else {
      await page.getByText(['unknown','stale'].includes(mode)?dictionary['updates.unknown_model']:dictionary['updates.no_update'],{exact:true}).waitFor()
      await page.getByLabel('LAN Access Code',{exact:true}).fill('test-confirmation')
      assert(await download.isDisabled())
      assert.equal(await dot.count(),0)
      assert.deepEqual(actions,[])
      assert.equal(await page.locator('input[accept=".cc2update"]').count(),1)
    }
    assert.equal(fetched,1);assert.equal(verified,1)
    assert.deepEqual(errors,[])
    console.log('PASS',model||'unknown',mode)
  } catch(e) {
    console.error((await page.locator('body').innerText()).slice(0,630),errors,fetched,verified)
    throw e
  } finally {await page.close()}
 }
} finally {await browser.close()}
