import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'
const root=fileURLToPath(new URL('..',import.meta.url))
process.env.CC2_BACKEND='http://127.0.0.1:1'
const server=await createServer({root,configFile:path.join(root,'vite.config.ts'),mode:'demo',server:{port:0,host:'127.0.0.1'}})
let browser
try {
  await server.listen()
  const origin=server.resolvedUrls.local[0].replace(/\/$/,'')
  browser=await chromium.launch({headless:true,...(process.env.CC2_BROWSER_PATH?{executablePath:process.env.CC2_BROWSER_PATH}:{})})
  for(const restore of [false,true]){
    const page=await browser.newPage({viewport:restore?{width:1280,height:840}:{width:390,height:844}})
    page.setDefaultTimeout(7500)
    const calls=[],errors=[]
    page.on('pageerror',e=>errors.push(e.message))
    await page.route('**/api/preferences',r=>r.fulfill({json:{language:'en',theme:'dark'}}))
    const token='ca'.repeat(16)
    await page.route('**/api/plates/native',async r=>{
      const req=r.request()
      assert.equal(req.method(),'POST')
      assert.equal(req.headers()['x-cc2-request'],'1')
      assert.equal(req.headers()['x-cc2-lan'],'TEST-CODE')
      calls.push(req.postData())
      return r.fulfill({json:calls.length===1?{native:1,present:13,undo:restore?2:0,token,sha256:'cd'.repeat(32)}:{native:1,restart_required:true}})
    })
    await page.goto(origin+'/#bed/plates')
    await Promise.all([page.waitForEvent('load'),page.selectOption('#preview-scene','idle')])
    const box=page.locator('[data-native-groups]')
    const remove=page.locator('button[title^="Mark the plate"]')
    await remove.waitFor()
    assert.equal(await box.count(),0,'the library no longer contains native reset')
    const advanced=async()=>{
      await page.goto(origin+'/#calibrations/advanced')
      await box.locator('summary').click()
      assert.equal(await page.locator('.cc2-native-tools, [data-nozzle-expansion]').count(),0)
    }
    if(!restore){
      await advanced()
      assert(await box.locator('#nc-code').isDisabled(),'a mounted plate blocks reset')
      await page.getByRole('button',{name:'Build plates & nozzles',exact:true}).click()
      await page.waitForURL('**/#bed/plates')
    }
    await remove.click()
    await remove.waitFor({state:'detached'})
    await advanced()
    await page.waitForSelector('#nc-code:enabled')
    assert.deepEqual(calls,[],'opening a section never sends a native command')
    const verify=box.getByRole('button',{name:'Verify'})
    assert(await verify.isDisabled())
    await box.locator('#nc-code').fill('TEST-CODE')
    if(!restore){
      await page.getByRole('tab',{name:'Tools',exact:true}).click()
      await box.waitFor({state:'detached'})
      await advanced()
      assert.equal(await box.locator('#nc-code').inputValue(),'','leaving Advanced clears the code')
      assert.deepEqual(calls,[])
      await box.locator('#nc-code').fill('TEST-CODE')
    }
    await verify.click()
    const boxes=box.getByRole('checkbox')
    await boxes.first().waitFor()
    assert.equal(await boxes.count(),5)
    assert(await boxes.nth(1).isDisabled())
    assert(await boxes.nth(4).isDisabled())
    const submit=box.getByRole('button',{name:restore?'Restore from backup':'Delete',exact:true})
    if(!restore){
      assert(await submit.isDisabled())
      await boxes.nth(0).check();await boxes.nth(3).check()
    }
    for(const choice of ['Cancel','Confirm']){
      await submit.click()
      const dialog=page.getByRole('dialog')
      await dialog.getByText(restore?'Mesh side B':'Input Shaper',{exact:false}).waitFor()
      assert.deepEqual(calls,['CHECK'])
      await dialog.getByRole('button',{name:choice,exact:true}).click()
      await dialog.waitFor({state:'hidden'})
    }
    await verify.waitFor({state:'hidden'})
    assert.deepEqual(calls,['CHECK',restore?'UNDO! '+token+'02':'RESET '+token+'09'])
    assert.deepEqual(errors,[])
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=window.innerWidth+1))
    await page.close()
  }
  console.log('PASS mobile + desktop, auth, choices, cancel, single reset, exact undo')
}finally{
  await browser?.close()
  await server.close()
}
