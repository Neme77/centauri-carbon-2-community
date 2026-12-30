import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

// The Calibrations page holds Input Shaper and PID tuning; Control keeps movement, temperatures,
// fans, tuning, extrusion and machine controls. Dashboard calibration shortcuts open this page.
const root = fileURLToPath(new URL('..', import.meta.url))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser, machine = 1, homed = 'xyz', age = 0
let status = { busy: false, command: '', output: '', completed: false, success: false }
const commands = []
try {
  await server.listen()
  const origin = server.resolvedUrls.local[0].replace(/\/$/, '')
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH, args: ['--no-sandbox'] } : {}) })
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  await page.route('**/api/preferences', r => r.fulfill({ json: { language: 'en', theme: 'dark', quick_actions: ['calibration:shaper', 'calibration:hotend', 'calibration:bed', 'page:control'] } }))
  await page.route('**/api/printer', r => r.fulfill({ json: { connected: true, last_message_age: age, machine: { status: machine }, motion: { homed_axes: homed }, print: { state: machine === 1 ? 'idle' : 'printing' }, extruder: { temperature: 25, target: 0 }, heater_bed: { temperature: 25, target: 0 }, tuning: { speed_percent: 100, flow_percent: 100 } } }))
  await page.route('**/api/pid', r => r.fulfill({ json: { busy: false, ready: false } }))
  await page.route('**/api/console', r => r.fulfill({ json: status }))
  await page.route('**/api/console/command', r => { commands.push(r.request().postData()); status = { busy: true, command: 'SHAPER_CALIBRATE', output: 'Measuring...', completed: false, success: false }; return r.fulfill({ status: 202, json: { accepted: true } }) })
  await page.goto(`${origin}#dashboard`)
  await page.locator('.cc2-quick-actions').waitFor()
  const quickBox = await page.locator('.cc2-quick-actions').boundingBox()
  const rightBox = await page.locator('.cc2-dashboard-primary > div:last-child').boundingBox()
  const frameBox = await page.locator('.cc2-camera-frame').boundingBox()
  assert.ok(Math.abs(quickBox.y + quickBox.height - rightBox.y - rightBox.height) < 2, 'quick actions fill column bottom')
  assert.ok(frameBox.height >= 180, 'camera never collapses below original desktop height')
  assert.equal(await page.locator('.cc2-camera-frame img').count(), 0, 'camera stays stopped during layout test')
  assert.equal(await page.locator('.cc2-tuning input[type=range]').count(), 2, 'dashboard retains speed and flow only')
  assert.equal(await page.locator('#tune-pressure-advance').count(), 0, 'Pressure Advance is confined to Control')

  // The menu has a Calibrations page, and the dashboard calibration shortcuts open it.
  assert.equal(await page.locator('#cc2-navigation a[href="#calibrations"]').count(), 1, 'Calibrations is in the menu')
  await page.locator('.cc2-quick-actions').getByRole('button', { name: 'Input Shaper', exact: true }).click()
  await page.waitForURL('**#calibrations')
  const shaper = page.locator('.cc2-shaper'), pid = page.locator('.cc2-pid')
  await shaper.waitFor()
  await pid.waitFor()
  await page.getByRole('heading', { name: 'Calibrations', exact: true }).waitFor()
  await page.getByText('Vibrations, temperature, load cell and extrusion', { exact: true }).waitFor()
  await page.locator('.cc2-native-tools').waitFor()
  assert.deepEqual(await page.getByRole('tab').allInnerTexts(), ['Tools', 'Nozzle expansion', 'Advanced'])
  await page.getByRole('heading', { name: 'Load cell', exact: true }).waitFor()
  await page.getByRole('heading', { name: 'Rotation Distance', exact: true }).waitFor()
  assert.equal(await page.locator('[data-native-groups], [data-nozzle-expansion]').count(), 0)
  await page.getByRole('button', { name: 'Read load cell', exact: true }).waitFor()
  await page.getByRole('button', { name: 'Read active distance', exact: true }).waitFor()
  assert.equal(await page.locator('#cc2-navigation a[href="#calibrations"]').getAttribute('aria-current'), 'page')
  await page.waitForFunction(() => !document.querySelector('[data-shaper-start]')?.disabled)
  const desktop = await Promise.all([shaper.boundingBox(), pid.boundingBox()])
  assert.ok(desktop[0].x < desktop[1].x && Math.abs(desktop[0].y - desktop[1].y) < 2, 'Input Shaper and PID sit side by side')
  const bottom = await Promise.all(['.cc2-cell-tools', '.cc2-rotation-tools'].map(sel => page.locator(sel).boundingBox()))
  assert.ok(bottom[0].y > desktop[0].y && Math.abs(bottom[0].y - bottom[1].y) < 2)
  assert.ok(bottom.every((card, i) => Math.abs(card.x - desktop[i].x) < 2), 'the second row aligns with the first')
  assert.ok(desktop[0].y < 400, 'the calibration cards start at the top of the page')

  // Control no longer hosts the two calibration cards; its bottom row keeps extrusion and machine controls.
  await page.goto(`${origin}#control`)
  await page.locator('.cc2-control-columns').waitFor()
  assert.equal(await page.locator('.cc2-shaper').count(), 0, 'Input Shaper moved out of Control')
  assert.equal(await page.locator('.cc2-pid').count(), 0, 'PID calibration moved out of Control')
  assert.equal(await page.locator('.cc2-native-tools').count(), 0, 'native calibration tools moved out of Control')
  assert.equal(await page.getByRole('button', { name: 'Read load cell', exact: true }).count(), 0)
  assert.equal(await page.getByRole('button', { name: 'Read active distance', exact: true }).count(), 0)
  const row = page.locator('.cc2-control-calibrations')
  const boxes = await Promise.all(['.cc2-extruder', '.cc2-machine'].map(s => row.locator(s).boundingBox()))
  assert.ok(boxes[0].x < boxes[1].x && Math.abs(boxes[0].y - boxes[1].y) < 2, 'extrusion and machine share the bottom row')
  const fans = await page.locator('.cc2-fans').boundingBox()
  const z = await page.locator('section').filter({ has: page.getByRole('heading', { name: 'Live Z Offset', exact: true }) }).boundingBox()
  const tuning = await page.locator('.cc2-control-columns .cc2-tuning').boundingBox()
  assert.equal(await page.locator('.cc2-tuning .cc2-rotation-tools').count(), 0, 'rotation moved out of print tuning')
  assert.equal(await page.locator('.cc2-tuning .cc2-native-tools').count(), 0, 'native calibration tools moved out of Control')
  const temperature = await page.locator('section').filter({ has: page.getByRole('heading', { name: 'Temperatures', exact: true }) }).boundingBox()
  assert.ok(Math.abs(temperature.y - z.y) < 8, 'temperature and offset columns start together')
  const sliders = page.locator('.cc2-control-columns .cc2-tuning')
  assert.equal(await sliders.locator('input[type=range]').count(), 3, 'Control adds Pressure Advance to speed/flow')
  for (const name of ['Print speed (%)', 'Flow (%)', 'Pressure Advance (s)'])
    assert.equal(await sliders.getByRole('slider', { name, exact: true }).count(), 1, `one named slider: ${name}`)
  assert.equal(await page.getByText('Enter a value from 0 to 100 and press Enter.', { exact: true }).count(), 0, 'redundant fan hint removed')
  assert.equal(commands.length, 0, 'opening tuning controls does not start calibration')

  // PID shortcuts open Calibrations and focus the matching temperature field.
  await page.goto(`${origin}#dashboard`)
  await page.locator('.cc2-quick-actions').waitFor()
  await page.locator('.cc2-quick-actions').getByRole('button', { name: 'Hotend PID', exact: true }).click()
  await page.waitForURL('**#calibrations')
  await page.waitForFunction(() => document.activeElement?.getAttribute('aria-label') === 'Calibration temperature: Nozzle')
  await page.goto(`${origin}#dashboard`)
  await page.locator('.cc2-quick-actions').waitFor()
  await page.locator('.cc2-quick-actions').getByRole('button', { name: 'Bed PID', exact: true }).click()
  await page.waitForURL('**#calibrations')
  await page.waitForFunction(() => document.activeElement?.getAttribute('aria-label') === 'Calibration temperature: Heated Bed')

  // Input Shaper: cancel sends nothing, confirm sends SHAPER_CALIBRATE, status and guards follow telemetry.
  await page.goto(`${origin}#calibrations`)
  await shaper.waitFor()
  const start = shaper.getByRole('button', { name: 'Calibrate vibrations', exact: true })
  // Home All is a separate, confirmed action. An accepted command alone cannot enable calibration.
  const home = shaper.getByRole('button', { name: 'Home All', exact: true })
  const homes = []
  await page.route('**/api/control', r => {
    const req = r.request()
    assert.equal(req.method(), 'POST')
    assert.equal(req.headers()['x-cc2-request'], '1')
    homes.push(req.postData())
    status = { busy: true, command: 'G28', output: '', completed: false, success: false }
    return r.fulfill({ status: 202, json: { accepted: true } })
  })
  await page.locator('[data-shaper-start]:enabled').waitFor()
  assert.ok(await home.isDisabled(), 'no redundant homing when XYZ are already known')
  homed = 'xy'
  await page.locator('[data-shaper-home]:enabled').waitFor()
  assert.ok(await start.isDisabled())
  await home.click()
  await page.getByRole('button', { name: 'Cancel', exact: true }).click()
  assert.deepEqual(homes, [])
  await home.click()
  age = 16
  await page.getByRole('button', { name: 'Confirm', exact: true }).click()
  await page.getByText('Refreshing printer state. Try again.', { exact: true }).waitFor()
  assert.deepEqual(homes, [], 'stale state during confirmation cancels the request')
  assert.ok(await home.isDisabled())
  age = 0
  await home.click()
  await Promise.all([
    page.waitForResponse('**/api/control'),
    page.getByRole('button', { name: 'Confirm', exact: true }).click(),
  ])
  assert.deepEqual(homes, ['home:ALL'])
  assert.ok(await start.isDisabled())
  assert.ok(await home.isDisabled())
  machine = 10
  homed = 'xyz'
  await shaper.getByText('Manual homing', { exact: true }).waitFor()
  assert.ok(await start.isDisabled(), 'axes may be reported before homing finishes')
  machine = 1
  status = { ...status, busy: false, completed: true, success: true }
  await page.locator('[data-shaper-start]:enabled').waitFor()
  assert.ok(await home.isDisabled())
  assert.deepEqual(commands, [], 'homing never starts the vibration test')
  assert.equal(new URL(page.url()).hash, '#calibrations')
  await start.click()
  await page.getByRole('button', { name: 'Cancel', exact: true }).click()
  assert.equal(commands.length, 0)
  await start.click()
  await page.getByRole('button', { name: 'Confirm', exact: true }).click()
  await page.waitForFunction(() => document.querySelector('.cc2-shaper').textContent.includes('Measuring...'))
  assert.deepEqual(commands, ['SHAPER_CALIBRATE'])
  assert.ok(await start.isDisabled())
  status = { busy: false, command: 'SHAPER_CALIBRATE', output: 'Suggested shaper X', completed: true, success: true }
  await page.waitForFunction(() => document.querySelector('.cc2-shaper').textContent.includes('Suggested shaper X'))
  homed = ''
  await page.waitForFunction(() => document.querySelector('[data-shaper-start]').disabled)
  machine = 2
  await page.waitForFunction(() => document.querySelector('.cc2-shaper').textContent.includes('Available when idle'))
  assert.ok(await home.isDisabled(), 'Home All is unavailable during a print')
  for (const width of [390, 768]) {
    await page.setViewportSize({ width, height: 1000 })
    await page.waitForTimeout(100)
    assert.ok(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), 'no horizontal overflow')
    const narrow = await Promise.all([shaper.boundingBox(), pid.boundingBox()])
    assert.ok(narrow[0].y < narrow[1].y, 'narrow calibration cards stack in order')
  }
  console.log('PASS calibration page placement desktop/mobile, menu and quick-action routing, confirmation, busy/homing/idle guards and output')
} finally {
  await browser?.close()
  await server.close()
}
