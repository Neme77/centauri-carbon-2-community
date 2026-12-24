import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

const root = fileURLToPath(new URL('..', import.meta.url))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser
try {
  await server.listen()
  const origin = server.resolvedUrls.local[0].replace(/\/$/, '')
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}) })
  const page = await browser.newPage({ viewport: { width: 390, height: 844 } })
  page.setDefaultTimeout(9000)
  const errors = []
  page.on('pageerror', e => errors.push(e.message))
  await page.route('**/api/preferences', r => r.fulfill({ json: { language: 'en', theme: 'dark' } }))
  const file = JSON.stringify({format:'cc2-control-backup', data:{sections:{plates:{plates:[{}],nozzles:[{}],measures:[{},{}]}}}})+'\n'
  const token = 'ab'.repeat(16)
  let calls = 0, committed = 0
  await page.route(/\/api\/plates\/reset(\/backup)?$/, async r => {
    const req=r.request()
    assert.equal(req.method(),'POST')
    assert.equal(req.headers()['x-cc2-request'],'1')
    assert.equal(req.headers()['x-cc2-lan'],'TEST-CODE')
    if(req.url().endsWith('/backup')){
      calls++
      return r.fulfill({contentType:'application/octet-stream',body:token+'\n'+file})
    }
    assert.equal(req.postData(),'RESET '+token)
    committed++
    return r.fulfill({json:{reset:true}})
  })
  await page.goto(origin+'/#bed/plates')
  await Promise.all([page.waitForEvent('load'), page.selectOption('#preview-scene','idle')])
  const box=page.locator('[data-plates-reset]')
  await box.locator('summary').click()
  const go=box.getByRole('button',{name:'Download backup'})
  assert(await go.isDisabled())
  for(const confirm of [false,true]){
    await box.locator('#plate-reset-code').fill('TEST-CODE')
    const [download]=await Promise.all([page.waitForEvent('download'),go.click()])
    assert.equal(await readFile(await download.path(),'utf8'),file)
    const dialog=page.getByRole('dialog')
    await dialog.getByText('1 plates, 2 measurements',{exact:false}).waitFor()
    assert.equal(committed,0)
    await dialog.getByRole('button',{name:confirm?'Confirm':'Cancel',exact:true}).click()
    await dialog.waitFor({state:'hidden'})
    assert.equal(await box.locator('#plate-reset-code').inputValue(),'')
  }
  await box.getByText('Library reset.',{exact:false}).waitFor()
  assert.equal(committed,1)
  assert.equal(calls,2)
  assert.deepEqual(errors,[])
  console.log('PASS Plates: download bytes, LAN, cancel, counts, single confirm, manual restart notice')
} finally {
  await browser?.close()
  await server.close()
}
