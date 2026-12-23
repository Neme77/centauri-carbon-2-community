import assert from 'node:assert/strict'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const demo = await fixture(`
  Object.assign(window.__CC2_PREVIEW, JSON.parse(sessionStorage.getItem('cc2-control-test-state') || '{}'))
  const fixtureFetch = window.fetch
  window.fetch = (url, options) => {
    if (url === '/api/printer' && new Headers(options?.headers).get('X-CC2-Motion') === '1')
      window.__CC2_PREVIEW.requestedMotionSnapshot = true
    if (url === '/api/printer' && new Headers(options?.headers).get('X-CC2-Head-Sensor') === '1') {
      return new Promise(resolve => {
        window.__CC2_PREVIEW.finishSensorCheck = () => {
          window.__CC2_PREVIEW.headFilament = window.__CC2_PREVIEW.sensorCheckValue
          resolve(fixtureFetch(url, options))
        }
      })
    }
    return fixtureFetch(url, options)
  }
`)
const browser = await chromium.launch(launchOptions)
try {
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  await page.addInitScript(() => {
    if (!localStorage.getItem('cc2-fixture-preferences'))
      localStorage.setItem('cc2-fixture-preferences', '{"language":"en","theme":"dark"}')
    // The job page shows its camera only after the Camera button; the page remembers that choice here.
    localStorage.setItem('cc2-job-camera', '1')
  })
  const errors = []
  page.on('pageerror', e => errors.push(e.message))
  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'first-press') {
    await page.goto(demo.url + '#dashboard')
    await page.waitForFunction(() => window.__CC2_PREVIEW.requestedMotionSnapshot)
    await page.getByRole('button', { name: 'Home All', exact: true }).click()
    await page.getByRole('button', { name: 'Confirm', exact: true }).click()
    await page.waitForFunction(() => window.__CC2_PREVIEW.commands.includes('home:ALL'))
    assert.deepEqual(await page.evaluate(() => window.__CC2_PREVIEW.commands), ['home:ALL'])
    console.log('PASS: dashboard requests a motion snapshot and submits Home once')
  }
  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'fans') {
    await page.goto(demo.url + '#control')
    await page.reload()
    await page.waitForFunction(() => window.__CC2_PREVIEW.requestedMotionSnapshot)
    const range = page.locator('.cc2-fans input[type=range]').first()
    await range.waitFor()
    const box = await range.boundingBox()
    assert(box)
    await page.mouse.move(box.x + 8, box.y + box.height / 2)
    await page.mouse.down()
    await page.mouse.move(box.x + box.width * 0.8, box.y + box.height / 2, { steps: 12 })
    await page.evaluate(() => { window.__CC2_PREVIEW.fans.part = 15 })
    await page.waitForTimeout(1800)
    assert.equal(await range.isDisabled(), false, 'slider must remain enabled during a held mouse drag')
    assert.equal((await page.evaluate(() => window.__CC2_PREVIEW.commands)).length, 0, 'mouse drag must not commit before release')
    const draft = Number(await range.inputValue())
    assert(draft >= 65, 'telemetry must not reset the dragged thumb')
    await page.mouse.up()
    await page.waitForFunction(() => window.__CC2_PREVIEW.commands.length === 1)
    assert.deepEqual(await page.evaluate(() => window.__CC2_PREVIEW.commands), [`fan:part:${draft}`])
    console.log('PASS: held mouse drag survives telemetry and commits exactly once on release')
  }
  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'camera') {
    for (const width of [1440, 1920, 768, 390]) {
      await page.setViewportSize({ width, height: 1000 })
      const dimensions = async route => {
        await page.goto(demo.url + '#' + route)
        const frame = page.locator('.cc2-camera-frame').first()
        await frame.waitFor()
        await page.waitForTimeout(400)
        return { frame: await frame.boundingBox(), card: await frame.locator('..').boundingBox() }
      }
      await page.goto(demo.url + '#dashboard')
      const flag = page.getByRole('checkbox', { name: 'Keep active', exact: true })
      await flag.uncheck()
      const before = {}
      for (const route of ['dashboard', 'job']) before[route] = await dimensions(route)
      await page.goto(demo.url + '#dashboard')
      await flag.check()
      for (const route of ['dashboard', 'job']) {
        const after = await dimensions(route)
        for (const element of ['frame', 'card']) for (const side of ['width', 'height']) {
          assert(Math.abs(before[route][element][side] - after[element][side]) <= 1,
            `${route}/${width} persistent ${element} ${side}: ${before[route][element][side]} -> ${after[element][side]}`)
        }
      }
    }
    console.log('PASS: persistent camera preserves normal card/frame dimensions on dashboard/job at four viewport widths')
  }
  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'extruder-layout') {
    await page.setViewportSize({ width: 1440, height: 1000 })
    await page.goto(demo.url + '#control')
    const card = page.locator('.cc2-extruder')
    const actions = ['Extrude', 'Retract', 'Dump snapped filament'].map(name =>
      card.getByRole('button', { name, exact: true })
    )
    const bounds = () => actions[0].evaluate(button => {
      const row = button.parentElement
      const rect = el => el.getBoundingClientRect().toJSON()
      return { row: rect(row), buttons: Array.from(row.children, rect) }
    })
    const fillsRow = (row, first, last) => {
      assert(Math.abs(first.left - row.left) <= 1)
      assert(Math.abs(last.right - row.right) <= 1)
    }
    await actions[2].waitFor()
    for (const width of [1000, 600]) {
      await card.evaluate((el, width) => { el.style.width = width + 'px' }, width)
      const { row, buttons: [extrude, retract, dump] } = await bounds()
      assert.equal(extrude.y, retract.y)
      assert.equal(extrude.y, dump.y)
      assert(Math.abs(extrude.width - retract.width) <= 1)
      if (width === 1000) assert(Math.abs(extrude.width - dump.width) <= 1)
      fillsRow(row, extrude, dump)
    }
    for (const width of [500, 360]) {
      await card.evaluate((el, width) => { el.style.width = width + 'px' }, width)
      const { row, buttons: [extrude, retract, dump] } = await bounds()
      assert.equal(extrude.y, retract.y)
      assert(dump.y > extrude.y)
      fillsRow(row, extrude, retract)
      fillsRow(row, dump, dump)
    }
    await page.setViewportSize({ width: 1440, height: 1000 })
    console.log('PASS: Extruder actions share a wide row and wrap inside a narrow card')
  }
  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'head-filament') {
    await page.goto(demo.url + '#control')
    const card = page.locator('.cc2-extruder')
    const waitForSensor = name => card.getByText(name, { exact: true }).waitFor()
    await waitForSensor('Unknown')
    for (const [value, label] of [[true, 'Filament present'], [false, 'Clear'], [null, 'Unknown']]) {
      await page.evaluate(value => { window.__CC2_PREVIEW.headFilament = value }, value)
      await waitForSensor(label)
    }
    const check = card.getByRole('button', { name: 'Check sensor' })
    const before = await card.locator('time').getAttribute('datetime')
    await check.click()
    await page.waitForFunction(() => window.__CC2_PREVIEW.finishSensorCheck)
    assert(await check.isDisabled())
    await page.evaluate(() => {
      window.__CC2_PREVIEW.sensorCheckValue = true
      window.__CC2_PREVIEW.finishSensorCheck()
    })
    await waitForSensor('Filament present')
    assert(await check.isEnabled())
    assert(Date.parse(await card.locator('time').getAttribute('datetime')) > Date.parse(before))
    console.log('PASS: head sensor follows live data, shows unknown, and checks on demand')
  }
  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'dump-hint') {
    await page.goto(demo.url + '#control')
    await page.evaluate(() => { window.__CC2_PREVIEW.temperature = 210 })
    const dump = page.getByRole('button', { name: 'Dump snapped filament', exact: true })
    const hint = page.getByRole('tooltip').filter({ hasText: 'extruder gears' })
    await page.waitForFunction(() => !document.querySelector('.cc2-extruder button[aria-describedby]')?.disabled)
    await dump.hover()
    await hint.waitFor()
    await page.mouse.move(0, 0)
    await hint.waitFor({ state: 'hidden' })
    await page.keyboard.press('Tab')
    await dump.focus()
    await hint.waitFor()
    await page.keyboard.press('Escape')
    await hint.waitFor({ state: 'hidden' })
    const touch = await browser.newPage({ hasTouch: true, viewport: { width: 380, height: 900 } })
    await touch.addInitScript(() => localStorage.setItem('cc2-fixture-preferences', '{"language":"en","theme":"dark"}'))
    await touch.goto(demo.url + '#control')
    const info = touch.getByRole('button', { name: 'About filament recovery' })
    const touchHint = touch.getByRole('tooltip').filter({ hasText: 'extruder gears' })
    await info.tap()
    await touchHint.waitFor()
    await info.tap()
    await touchHint.waitFor({ state: 'hidden' })
    await touch.close()
    console.log('PASS: Dump help opens on hover, keyboard focus, and tap')
  }
  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'extrusion') {
    const status = async (values) => {
      await page.evaluate(values => sessionStorage.setItem('cc2-control-test-state', JSON.stringify(values)), values)
      await page.reload()
      await page.locator('.cc2-extruder').waitFor()
    }
    await page.goto(demo.url + '#control')
    const card = page.locator('.cc2-extruder')
    const extrude = card.getByRole('button', { name: 'Extrude', exact: true })
    const dump = card.getByRole('button', { name: 'Dump snapped filament' })
    await status({ status: 2, printState: 'paused', temperature: 210 })
    await card.getByText('Paused', { exact: true }).waitFor()
    assert(await extrude.isDisabled())
    assert(await dump.isDisabled())
    await status({ status: 1, subStatus: 2503, printState: 'cancelled', temperature: 210, homedAxes: 'xyz' })
    await card.getByText('Stopping', { exact: true }).waitFor()
    assert(await extrude.isDisabled())
    assert(await dump.isDisabled())
    assert(await page.getByRole('button', { name: 'Home All', exact: true }).isDisabled())
    await status({ status: 1, subStatus: 2504, printState: 'cancelled', temperature: 120 })
    await card.getByText('Nozzle is 120.0 °C, needs 170 °C', { exact: true }).waitFor()
    assert(await extrude.isDisabled())
    assert(await dump.isDisabled())
    await status({ status: 1, subStatus: 2504, printState: 'cancelled', temperature: 170 })
    await page.waitForFunction(() => !document.querySelector('.cc2-extruder button[disabled]'))
    assert(await extrude.isEnabled())
    await extrude.click()
    await page.waitForFunction(() => window.__CC2_PREVIEW.commands.includes('extrude:10'))
    await dump.click()
    await page.getByRole('button', { name: 'Confirm', exact: true }).click()
    const progress = card.getByRole('status')
    await progress.getByText('0 mm pushed.', { exact: true }).waitFor()
    assert(await dump.isDisabled())
    assert(await extrude.isDisabled())
    await page.evaluate(() => { window.__CC2_PREVIEW.dump.pushed_mm = 20 })
    await progress.getByText('20 mm pushed.', { exact: true }).waitFor()
    await card.getByRole('button', { name: 'Cancel', exact: true }).click()
    await progress.getByText('20 mm pushed. Cancelled.', { exact: true }).waitFor()
    assert(await dump.isEnabled())
    await dump.click()
    await page.getByRole('button', { name: 'Confirm', exact: true }).click()
    await page.evaluate(() => {
      window.__CC2_PREVIEW.dump = { running: false, pushed_mm: 23, reason: 'clear' }
    })
    await progress.getByText('23 mm pushed. Head sensor is clear.', { exact: true }).waitFor()
    // OrcaSlicer's device WebView can report hidden even during interaction.
    await page.evaluate(() => {
      Object.defineProperty(document, 'hidden', { configurable: true, get: () => true })
      document.dispatchEvent(new Event('visibilitychange'))
    })
    await dump.click()
    await page.getByRole('button', { name: 'Confirm', exact: true }).click()
    await page.waitForFunction(() =>
      window.__CC2_PREVIEW.commands.filter(command => command === 'dump_filament:heartbeat:preview-3').length >= 2,
    undefined, { timeout: 4400 })
    await page.evaluate(() => {
      delete document.hidden
      document.dispatchEvent(new Event('visibilitychange'))
    })
    await page.evaluate(() => { location.hash = '#console' })
    await page.waitForFunction(() => window.__CC2_PREVIEW.commands.includes('dump_filament:cancel:preview-3'))
    assert.equal(await page.evaluate(() => window.__CC2_PREVIEW.dump.running), false)
    console.log('PASS: dump confirmation, progress, owner heartbeat, page exit, cancel and success')
    console.log('PASS: hot pause, native stopping, cold idle and extrusion at 170 C')
  }

  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'dropped-cancel') {
    await page.goto(demo.url + '#control')
    await page.evaluate(() => {
      sessionStorage.setItem('cc2-control-test-state', JSON.stringify({
        status: 1, subStatus: 0, printState: 'standby', temperature: 190,
      }))
    })
    await page.reload()
    const card = page.locator('.cc2-extruder')
    await card.getByRole('button', { name: 'Dump snapped filament' }).click()
    await page.getByRole('button', { name: 'Confirm', exact: true }).click()
    await page.waitForFunction(() => window.__CC2_PREVIEW.commands.includes('dump_filament:heartbeat:preview-1'))
    assert(await card.getByRole('button', { name: 'Check sensor' }).isDisabled())
    await page.evaluate(() => {
      const fetch = window.fetch
      window.dumpCancelTraffic = { attempts: [], heartbeats: 0, reads: 0 }
      window.fetch = (url, options) => {
        const body = options?.body
        const traffic = window.dumpCancelTraffic
        if (url === '/api/control' && typeof body === 'string') {
          if (body.startsWith('dump_filament:cancel')) {
            traffic.attempts.push(body)
            return Promise.reject(new TypeError('Failed to fetch'))
          }
          if (body.startsWith('dump_filament:heartbeat:')) traffic.heartbeats++
        }
        if (url === '/api/dump-filament') traffic.reads++
        return fetch(url, options)
      }
    })
    await card.getByRole('button', { name: 'Cancel', exact: true }).click()
    await page.waitForFunction(() => window.dumpCancelTraffic.attempts.length === 1)
    await page.waitForTimeout(5800)
    const traffic = await page.evaluate(() => window.dumpCancelTraffic)
    assert.equal(traffic.heartbeats, 0, 'a lost Cancel must end owner renewal')
    assert.deepEqual(traffic.attempts, ['dump_filament:cancel:preview-1'])
    assert(traffic.reads >= 2, 'the page must continue read-only polling after Cancel')
    console.log('PASS: dropped Cancel ends owner renewal while read-only polling continues')
  }

  if (!process.env.CC2_TEST_CASE || process.env.CC2_TEST_CASE === 'dump-recovery') {
    await page.goto(demo.url + '#control')
    await page.evaluate(() => {
      sessionStorage.setItem('cc2-control-test-state', JSON.stringify({
        status: 1, subStatus: 2503, temperature: 190,
        dump: { running: false, pushed_mm: 10, reason: 'recovery', awaiting_completion: false },
      }))
    })
    await page.reload()
    const card = page.locator('.cc2-extruder')
    await card.getByRole('status').getByText(/Filament motion could not be confirmed/).waitFor()
    assert(await card.getByRole('button', { name: 'Dump snapped filament' }).isDisabled())
    assert(await card.getByRole('button', { name: 'Extrude', exact: true }).isDisabled())
    assert(await page.getByRole('button', { name: 'Restart printer' }).first().isEnabled())
    const heaters = page.getByRole('button', { name: 'Heaters Off', exact: true })
    await heaters.click()
    await page.getByRole('button', { name: 'Confirm', exact: true }).click()
    await page.waitForFunction(() => window.__CC2_PREVIEW.commands.includes('system:heaters_off'))
    const retry = card.getByRole('button', { name: 'Check motion again' })
    await retry.click()
    await page.waitForFunction(() => window.__CC2_PREVIEW.commands.includes('dump_filament:retry_completion'))
    await card.getByRole('status').getByText(/A command is running/).waitFor()
    assert(await retry.isDisabled())
    console.log('PASS: dump recovery instructions and controls are available while motion stays disabled')
  }
  assert.deepEqual(errors, [])
} finally {
  await browser.close()
  await demo.cleanup()
}
