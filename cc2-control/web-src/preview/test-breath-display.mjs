// Demo data and loopback only. No accessory or printer requests.
import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'
const root = fileURLToPath(new URL('..', import.meta.url))
const en = JSON.parse(await readFile(path.join(root, 'public/locales/en.json'), 'utf8'))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({root,configFile:path.join(root,'vite.config.ts'),mode:'demo',server:{port:0,host:'127.0.0.1'}})
let browser
try {
  await server.listen()
  const origin=server.resolvedUrls.local[0].replace(/\/$/,'')
  browser=await chromium.launch({headless:true,executablePath:process.env.CC2_CHROME})
  const page=await browser.newPage()
  page.setDefaultTimeout(7500)
  const posts=[],errors=[]
  page.on('pageerror',e=>errors.push(e.message))
  let binding='off'
  await page.route('**/*',async r=>{
    const req=r.request(),url=new URL(req.url())
    if(url.origin!==origin)return r.abort()
    if(req.method()==='POST'&&url.pathname.startsWith('/api/'))posts.push([url.pathname,req.postData()])
    if(url.pathname==='/api/breath-binding')return r.fulfill({json:{breath_supported:true,breath_display:binding}})
    if(url.pathname!=='/api/experiments')return r.continue()
    if(req.method()==='POST'){
      assert.equal(req.headers()['x-cc2-lan'],'demo-test')
      const [tag,old,kind,ip]=req.postData().split(':')
      assert.equal(tag,'breath')
      assert.equal(old,binding)
      binding=kind==='off'?'off':kind+'@'+ip
    }
    await r.fulfill({json:req.method()==='POST'?{breath_supported:true,breath_display:binding}:{schema:1,ready:true,editable:true,native_popups:true,native_popups_supported:true,native_popups_editable:true}})
  })
  await page.goto(origin+'/#settings/integrations')
  await Promise.all([page.waitForEvent('load'),page.selectOption('#preview-scene','idle')])
  const box=page.locator('[data-breath-display]')
  const toggle=box.getByRole('switch')
  const integration=page.getByRole('switch',{name:en['settings.pandabreath_page'].replace(/\{name\}/g,'Panda Breath'),exact:true})
  await integration.waitFor()
  assert.equal(await box.count(),0)
  await integration.click()
  await box.waitFor()
  const save=page.getByRole('button',{name:en['settings.save_address'],exact:true})
  assert(await toggle.isDisabled())
  await page.fill('#pandabreath-host','192.168.3.8')
  await save.click()
  assert(await toggle.isDisabled())
  assert.deepEqual(posts,[])
  await page.fill('#breath-lan','demo-test')
  await toggle.click()
  await box.getByText('Panda Breath · 192.168.3.8').waitFor()
  await integration.click()
  assert(await box.isVisible())
  await page.fill('#breath-lan','demo-test')
  await toggle.click()
  await box.getByText('Panda Breath · 192.168.3.8').waitFor({state:'hidden'})
  await page.getByRole('switch',{name:en['settings.pandabreath_dragonbreath'],exact:true}).click()
  await page.fill('#dragon-key','demo-key')
  await page.fill('#breath-lan','demo-test')
  await toggle.click()
  await box.getByText('Dragon Breath · 192.168.3.8').waitFor()
  assert.deepEqual(posts,['breath:off:P:192.168.3.8:','breath:P@192.168.3.8:off','breath:off:D:192.168.3.8:demo-key'].map(body=>['/api/experiments',body]))
  assert(!(await page.evaluate(()=>JSON.stringify(localStorage))).includes('demo-key'))
  assert.deepEqual(errors,[])
  console.log('PASS opt-in, address and LAN code, unlink, Dragon binding, no saved token or accessory command')
}finally{
  if(browser)await browser.close()
  await server.close()
}
