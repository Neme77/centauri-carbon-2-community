import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

// The print dialog offers each tool the one Canvas slot that holds the file's filament: the same material (the
// slot's type, or its name without a type, ignoring case) and colour (any hex case, an alpha left out), in a
// slot that is not reported empty. No such slot or two of them leave the tool unset. The operator's own choice
// is kept, and a queued job can still take another filament of the inventory.
const root = fileURLToPath(new URL('..', import.meta.url))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser
try {
  await server.listen()
  const origin = server.resolvedUrls.local[0].replace(/\/$/, '')
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH, args: ['--no-sandbox', '--disable-gpu', '--disable-software-rasterizer', '--no-zygote'] } : {}) })
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  const errors = [], starts = [], queued = []
  page.on('pageerror', e => errors.push(e.message))
  await page.route('**/api/preferences', r => r.fulfill({ json: { language: 'en', theme: 'dark' } }))
  await page.route('**/api/mesh', r => r.fulfill({ json: { result: { status: { bed_mesh: { profiles: { default: {}, default1: {} } } } } } }))
  await page.route('**/api/gcode-files/print', r => {
    starts.push(r.request().postData())
    return r.fulfill({ status: 202, json: { accepted: true } })
  })
  page.on('request', r => {
    if (r.method() === 'POST' && new URL(r.url()).pathname === '/api/queue/add') queued.push(r.postData() || '')
  })
  let filaments = [], trays = []
  await page.route('**/api/gcode-files/inspect', r =>
    r.fulfill({ json: { tools: filaments.map(f => f.tool), filaments } })
  )
  await page.route('**/api/canvas', r =>
    r.fulfill({ json: { telemetry: { result: { canvas_info: { canvas_list: [{ connected: 1, tray_list: trays }] } } } } })
  )
  const send = (to, data) => page.request.post(`${origin}${to}`, { headers: { 'X-CC2-Request': '1' }, data })
  await page.goto(`${origin}/#files`)
  await page.selectOption('#preview-scene', 'idle')
  const dialog = page.getByRole('dialog')
  const tool = n => dialog.getByRole('group', { name: `Filament T${n}`, exact: true })
  const chosen = async n => {
    const radio = tool(n).locator('input[type="radio"]:checked')
    return (await radio.count()) ? radio.getAttribute('value') : null
  }
  const open = async (files, slots) => {
    filaments = files
    trays = slots
    await page.getByRole('button', { name: 'Print', exact: true }).first().click()
    await dialog.waitFor()
    await tool(files[0].tool).waitFor()
  }
  const close = async () => {
    await dialog.getByRole('button', { name: 'Cancel', exact: true }).click()
    await dialog.waitFor({ state: 'hidden' })
  }

  // The reported case: T0 black PLA is in Slot 3 and T1 green PLA in Slot 1, both exact matches.
  const reported = [
    { tray_id: 0, filament_type: 'PLA', filament_name: 'PLA', filament_color: '#02E601', status: 1 },
    { tray_id: 1, filament_type: 'PETG', filament_name: 'PETG', filament_color: '#FFFFFF', status: 1 },
    { tray_id: 2, filament_type: 'PLA', filament_name: 'PLA', filament_color: '#000000', status: 1 },
    { tray_id: 3, filament_type: 'PLA', filament_name: 'PLA', filament_color: '#FFFFFF', status: 1 },
  ]
  const fluxDispenser = [
    { tool: 0, color: '#000000', material: 'PLA' },
    { tool: 1, color: '#02E601', material: 'PLA' },
  ]
  await open(fluxDispenser, reported)
  assert.equal(await chosen(0), '2', 'T0 PLA #000000 starts on Slot 3')
  assert.equal(await chosen(1), '0', 'T1 PLA #02E601 starts on Slot 1')
  assert.equal(starts.length, 0, 'a preselected slot never starts a print by itself')
  if (process.env.CC2_SCREENSHOTS) {
    await page.waitForTimeout(400) // the dialog has risen in
    await page.screenshot({ path: path.join(process.env.CC2_SCREENSHOTS, 'slot-autopick-desktop.png'), fullPage: false })
    await dialog.evaluate(d => { d.scrollTop = 0 })
    await page.setViewportSize({ width: 390, height: 844 })
    await page.waitForTimeout(200)
    await page.screenshot({ path: path.join(process.env.CC2_SCREENSHOTS, 'slot-autopick-mobile.png') })
    await page.setViewportSize({ width: 1440, height: 1000 })
  }
  await dialog.getByRole('button', { name: 'Start print', exact: true }).click()
  await dialog.waitFor({ state: 'hidden' })
  assert.equal(starts.at(-1).split('\n')[2], '0:2,1:0', 'the confirmed start carries the preselected slots')

  // Hex and material case do not matter, nor the alpha of an eight-digit colour; a slot without a type is
  // judged by its name.
  await open(
    [{ tool: 0, color: '#02e601ff', material: 'pla' }],
    [
      { tray_id: 0, filament_name: 'Pla', filament_color: '02E601' },
      { tray_id: 1, filament_type: 'PLA', filament_color: '#00FF00' },
      { tray_id: 2, filament_type: 'PETG', filament_color: '#02E601' },
    ]
  )
  assert.equal(await chosen(0), '0', 'the same filament in another notation matches')
  await close()

  // No slot holds the filament: the tool stays unset, and a start asks for a slot.
  await open([{ tool: 0, color: '#123456', material: 'PLA' }], reported)
  assert.equal(await chosen(0), null, 'no matching slot leaves the tool unset')
  await dialog.getByRole('button', { name: 'Start print', exact: true }).click()
  await dialog.getByText('Choose a Canvas slot for every filament.', { exact: true }).waitFor()
  await close()

  // A material alone, or a colour alone, is not a match.
  await open([{ tool: 0, color: '#FFFFFF', material: 'PLA' }, { tool: 1, color: '#000000', material: 'PETG' }], [
    reported[0], reported[1], reported[2], { ...reported[3], filament_color: '#EEEEEE' },
  ])
  assert.equal(await chosen(0), null, 'the same colour in another material is no match')
  assert.equal(await chosen(1), null, 'the same material in another colour is no match')
  await close()

  // Two slots hold the filament: the operator chooses.
  await open(fluxDispenser, [...reported.slice(0, 3), { ...reported[3], filament_color: '#000000' }])
  assert.equal(await chosen(0), null, 'two matching slots leave the tool unset')
  assert.equal(await chosen(1), '0', 'the other tool still gets its single match')
  await close()

  // An empty slot keeps the label of its last spool: it is never offered for a print.
  await open(fluxDispenser, [reported[0], reported[1], { ...reported[2], status: 0 }, reported[3]])
  assert.equal(await chosen(0), null, 'a slot reported empty is not preselected')
  await close()

  // A file that names no material or no colour preselects nothing.
  await open([{ tool: 0, color: '#000000', material: '' }, { tool: 1, color: '', material: 'PLA' }], reported)
  assert.equal(await chosen(0), null)
  assert.equal(await chosen(1), null)
  await close()

  // The operator's choice stands, through the launch choice; with spool tracking on, a queued job can still take
  // another filament of the inventory instead of the preselected slot.
  assert.equal((await send('/api/spools/enable', 'on')).status(), 200)
  for (let i = 0; i < 2; i++) await page.waitForResponse(r => new URL(r.url()).pathname === '/api/printer')
  await open(fluxDispenser, reported)
  await tool(0).getByRole('radio', { name: /Slot 4/ }).check()
  await dialog.locator('[data-launch="queue"]').click()
  await dialog.locator('[data-launch="now"]').click()
  assert.equal(await chosen(0), '3', 'the operator\'s slot is kept')
  assert.equal(await chosen(1), '0')
  await dialog.locator('[data-launch="queue"]').click()
  const stock = dialog.locator('[data-feed-stock="1"]')
  await page.waitForFunction(() => !document.querySelector('[data-feed-stock="1"] input[type=radio]')?.hasAttribute('disabled'))
  await stock.locator('input[type=radio]').check()
  await stock.locator('[data-stock-brand="elegoo"]').click()
  await stock.locator('[data-stock-kind="petg"]').click()
  await stock.locator('[data-stock-level="colour"]').getByRole('radio').first().click()
  assert.equal(await tool(1).locator('input[type="radio"][value="stock"]').isChecked(), true, 'another filament can replace the preselection')
  await dialog.locator('[data-print-submit]').click()
  await dialog.waitFor({ state: 'hidden' })
  const add = queued.at(-1).split('\n')
  assert.equal(add[2], '0:3', 'T0 goes to the slot the operator chose')
  assert.match(add[12], /^1\t\tPETG\t#[0-9A-F]{6}$/, 'T1 waits for the filament of the inventory')
  assert.equal(starts.length, 1, 'only the confirmed start was sent')
  assert.deepEqual(errors, [])
  console.log('PASS: the one matching Canvas slot is preselected; no match, two matches and empty slots are left alone; the operator\'s choice is kept')
} finally {
  await browser?.close()
  await server.close()
}
