// New UI only. Demo data and loopback HTTP, no printer or restart handlers.
import assert from 'node:assert/strict'
import { readFile, mkdir } from 'node:fs/promises'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

const root = fileURLToPath(new URL('..', import.meta.url))
const en = JSON.parse(await readFile(path.join(root, 'public/locales/en.json'), 'utf8'))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser
try {
  await server.listen()
  const origin = server.resolvedUrls.local[0].replace(/\/$/, '')
  browser = await chromium.launch({ headless: true, executablePath: process.env.CC2_CHROME })
  const page = await browser.newPage({ viewport: { width: 1280, height: 900 } })
  page.setDefaultTimeout(9000)
  const errors = [], posts = []
  page.on('pageerror', e => errors.push(e.message))
  const rev = c => c.repeat(64)
  let state = { revision: rev('a'), editable: true, base: [15,70], saved: [-1,-1], expected: [-1,-1], pending: false, conflict: false }
  let reads = 0
  await page.route('**/*', async route => {
    const req = route.request()
    const url = new URL(req.url())
    if (url.origin !== origin) return route.abort()
    if (req.method() === 'POST' && url.pathname.startsWith('/api/')) posts.push([url.pathname,req.postData()])
    if (url.pathname !== '/api/canvas/purge') return route.continue()
    if (req.method() === 'GET') reads++
    else {
      const [,i,k] = req.postData().split(':')
      const saved = [i,k].map((v,j) => v === 'keep' ? state.saved[j] : v === 'default' ? -1 : Number(v))
      state = { ...state, revision: rev('b'), saved, expected: saved, pending: true, conflict: false }
    }
    await route.fulfill({ json: state })
  })
  await page.goto(origin + '/#canvas')
  await Promise.all([page.waitForEvent('load'), page.selectOption('#preview-scene','idle')])
  const box = page.locator('[data-canvas-purge]')
  const toggles = box.getByRole('switch')
  const inputs = box.locator('input')
  const save = box.getByRole('button',{name:en['canvas.unload_save'],exact:true})
  const refresh = box.getByRole('button',{name:en['network.refresh'],exact:true})
  await box.waitFor()
  assert.equal(reads,0)
  await box.locator('summary').click()
  await inputs.first().waitFor()
  assert.deepEqual(await inputs.evaluateAll(nodes => nodes.map(n => [n.value,n.disabled])),[['15',true],['70',true]])
  assert(await save.isDisabled())
  assert.deepEqual(posts,[])
  console.log('PASS default switches, lazy reading and no automatic saves')
  await toggles.first().click()
  await inputs.first().fill('256')
  assert(await save.isDisabled())
  await inputs.first().fill('0')
  await save.click()
  await box.getByRole('status').waitFor()
  assert.deepEqual(posts, [['/api/canvas/purge',rev('a')+':0:keep']])
  console.log('PASS I zero and K untouched')
  await toggles.last().click()
  await inputs.last().fill('9')
  assert(await save.isDisabled())
  await inputs.last().fill('125')
  state = { ...state, revision:rev('c'), saved:[-1,-1], conflict:true }
  await box.getByText(en['canvas.purge_refresh']).waitFor()
  assert.equal(await inputs.last().inputValue(),'125')
  assert(await save.isDisabled())
  assert.equal(posts.length,1)
  await refresh.click()
  await box.getByRole('alert').filter({ hasText:'I 0' }).waitFor()
  console.log('PASS external save detected without automatic rewrite or loss of draft')
  await toggles.last().click()
  await inputs.last().fill('125')
  await save.click()
  await box.getByRole('status').waitFor()
  assert.deepEqual(posts[1],['/api/canvas/purge',rev('c')+':default:125'])
  await page.setViewportSize({width:375,height:812})
  await box.scrollIntoViewIfNeeded()
  assert(await box.evaluate(e=>e.scrollWidth<=e.clientWidth+1))
  if (process.argv[2]) {
    await mkdir(process.argv[2],{recursive:true})
    await box.screenshot({path:path.join(process.argv[2],'canvas-mobile.png')})
  }
  await toggles.last().click()
  await save.click()
  await box.getByText(en['canvas.purge_saved'].replace('{value}','125')).waitFor({state:'hidden'})
  assert.deepEqual(posts[2],['/api/canvas/purge',rev('b')+':keep:default'])
  console.log('PASS K, independent reset and narrow layout')
  state = {...state, editable:false, saved:[8,70], expected:[-1,-1], conflict:true}
  await refresh.click()
  await box.getByText(en['canvas.purge_locked']).waitFor()
  assert(await toggles.first().isDisabled() && await save.isDisabled())
  assert.equal(posts.length,3)
  assert.deepEqual(errors,[])
  console.log('PASS foreign values locked, no restart or other POST')
} finally {
  if (browser) await browser.close()
  await server.close()
}
