// Bed levelling, tab "Simple screw tilt": the Run button sends the four-corner measurement (`screws:measure`) after the
// confirmation, the page follows the console until the measurement ends and then shows one "adjust CW 00:09" per screw, the
// way Klipper's SCREWS_TILT_CALCULATE writes it. The thread and the direction change the result without a new measurement.
import assert from 'node:assert/strict'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { createServer } from 'vite'
import { chromium } from 'playwright'

const root = fileURLToPath(new URL('..', import.meta.url))
process.env.CC2_BACKEND = 'http://127.0.0.1:1'
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' }, logLevel: 'error' })
let browser
try {
  await server.listen()
  browser = await chromium.launch({
    headless: true,
    ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH, args: ['--no-sandbox'] } : process.env.CC2_BROWSER_EXECUTABLE ? { executablePath: process.env.CC2_BROWSER_EXECUTABLE } : {}),
  })
  const origin = server.resolvedUrls.local[0].replace(/\/$/, '')
  const errors = []
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  page.on('pageerror', e => errors.push(e.message))
  await page.goto(origin)
  await page.locator('#cc2-preview-banner').waitFor()
  await Promise.all([page.waitForEvent('load'), page.locator('#preview-scene').selectOption('idle')])
  await page.locator('#cc2-preview-banner').waitFor()

  // The simulated service: front left -0.100, front right 0, rear right -0.100, rear left -0.135 (three probes each).
  const heights = [[27.9, 25.95, -0.1], [227.15, 25.95, 0], [227.15, 225.5, -0.1], [27.9, 225.5, -0.135]]
  const output = heights.map(([x, y, z]) => `// probe at ${x.toFixed(3)},${y.toFixed(3)} is z=${z.toFixed(6)}\n`.repeat(3)).join('')
  let stage = 'idle', busyPolls = 0
  const sent = []
  await page.route(/\/api\/console(\?.*)?$/, route => {
    if (route.request().method() !== 'GET') return route.fallback()
    if (stage === 'running' && ++busyPolls > 2) stage = 'done'
    const json =
      stage === 'running'
        ? { busy: true, completed: false, success: false, generation: 701, command: 'SAVE_GCODE_STATE NAME=CC2_SCREW_MEASURE', output: '' }
        : stage === 'done'
          ? { busy: false, completed: true, success: true, generation: 701, command: 'SAVE_GCODE_STATE NAME=CC2_SCREW_MEASURE', output }
          : { busy: false, completed: false, success: false, generation: 700, command: '', output: '' }
    return route.fulfill({ json })
  })
  await page.route('**/api/control', route => {
    if (route.request().method() !== 'POST') return route.fallback()
    sent.push(route.request().postData())
    stage = 'running'
    return route.fulfill({ status: 202, json: { accepted: true } })
  })

  await page.goto(`${origin}/#bed/tilt`)
  await page.getByRole('heading', { name: 'Simple Screw Tilt Calculate' }).waitFor()
  assert.equal(await page.getByTestId('tilt-grid').count(), 0, 'no result before a measurement')
  // The drawing of the bed is there from the start: four numbered screws at their real places, nothing to turn yet.
  const map = page.getByTestId('tilt-bed-map')
  assert.equal(await map.isVisible(), true, 'the bed drawing shows before a measurement')
  assert.deepEqual(await map.locator('[data-screw-map] > text').allTextContents(), ['1', '2', '3', '4'])
  assert.equal(await map.locator('[data-screw-map] path').count(), 0, 'no arrows before a measurement')
  const box = await map.locator('svg').boundingBox()
  assert.ok(Math.abs(box.width - box.height) < 1, 'the 256 x 256 mm bed is drawn square')

  // A bed temperature outside 30 to 110 locks the button.
  const run = page.getByRole('button', { name: 'Run SCREWS_TILT_CALCULATE' })
  const temp = page.locator('input[inputmode="numeric"]')
  await temp.fill('20')
  assert.equal(await run.isDisabled(), true, 'invalid bed temperature locks the button')
  await temp.fill('60')
  assert.equal(await run.isDisabled(), false)

  await run.click()
  await page.getByRole('button', { name: 'Confirm' }).click()
  await page.getByTestId('tilt-grid').waitFor({ timeout: 20000 })
  assert.deepEqual(sent, ['screws:measure'], 'one four-corner measurement at the default 60 °C')

  const tile = name => page.locator('[data-screw]', { hasText: name })
  const adjust = async name => (await tile(name).getAttribute('data-screw'))
  assert.equal(await adjust('Front left'), 'base')
  assert.equal(await adjust('Front right'), 'CW 00:09')
  assert.equal(await adjust('Back right'), 'CCW 00:00')
  assert.equal(await adjust('Back left'), 'CCW 00:03')
  // The drawing gets the same turns: an arrow on each screw to turn, mirrored for CCW, none on the base screw.
  const onMap = id => map.locator(`[data-screw-map="${id}"]`)
  assert.equal(await onMap('FL').getAttribute('data-screw-turn'), 'base')
  assert.equal(await onMap('FL').locator('path').count(), 0, 'the base screw has no arrow')
  assert.equal(await onMap('FR').getAttribute('data-screw-turn'), 'CW 00:09')
  assert.equal(await onMap('FR').locator('path').count(), 1)
  assert.doesNotMatch((await onMap('FR').locator('g').getAttribute('transform')) ?? '', /scale/, 'CW is not mirrored')
  assert.equal(await onMap('RL').getAttribute('data-screw-turn'), 'CCW 00:03')
  assert.match((await onMap('RL').locator('g').getAttribute('transform')) ?? '', /scale\(-1 1\)/, 'CCW is the mirror image')
  // A "00:00" turn is nothing to turn: no arrow on the drawing or in the tile.
  assert.equal(await onMap('RR').locator('path').count(), 0)
  assert.equal(await tile('Back right').locator('[data-turn]').count(), 0)
  assert.equal(await tile('Front right').locator('[data-turn="CW"]').count(), 1)
  const report = await page.getByTestId('tilt-report').innerText()
  assert.match(report, /front right screw : x=227\.2, y=25\.9, z=0\.00000 : adjust CW 00:09/)
  assert.equal(await page.getByRole('button', { name: 'Measure again' }).isVisible(), true, 'the button now measures again')

  // Cancelling the question keeps the last measurement on show and sends nothing.
  await page.getByRole('button', { name: 'Measure again' }).click()
  await page.getByRole('button', { name: 'Cancel' }).click()
  assert.equal(await page.getByTestId('tilt-grid').isVisible(), true, 'cancelled: the last measurement stays')
  assert.equal(await adjust('Front right'), 'CW 00:09')
  assert.deepEqual(sent, ['screws:measure'], 'cancelled: nothing new is sent')

  // The other thread turns every direction around, without a new measurement.
  await page.locator('select').nth(0).selectOption('CW-M4')
  assert.equal(await adjust('Front right'), 'CCW 00:09')
  assert.equal(await adjust('Back left'), 'CW 00:03')
  // Direction CW on a clockwise thread: the highest screw (front right, 0) becomes the base, so every other turn is CW.
  await page.locator('select').nth(1).selectOption('CW')
  assert.equal(await adjust('Front right'), 'base')
  assert.equal(await adjust('Back left'), 'CW 00:12')
  assert.equal(await adjust('Front left'), 'CW 00:09')
  // The choices stay in this browser.
  await page.reload()
  await page.getByRole('heading', { name: 'Simple Screw Tilt Calculate' }).waitFor()
  assert.equal(await page.locator('select').nth(0).inputValue(), 'CW-M4')
  assert.equal(await page.locator('select').nth(1).inputValue(), 'CW')
  assert.deepEqual(errors, [], 'no page errors')
  console.log('PASS simple screw tilt: measurement, confirmation, follow-up, thread and direction in the browser')
} finally {
  await browser?.close()
  await server.close()
}
