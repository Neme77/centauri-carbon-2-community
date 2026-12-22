import assert from 'node:assert/strict'
import { chromium } from 'playwright'
import { fixture, launchOptions } from './fixture.mjs'

const demo = await fixture('window.__CC2_PREVIEW.customButtons = { revision: 0, buttons: [], preferences_recovered: true }')
const browser = await chromium.launch(launchOptions)
try {
  const page = await browser.newPage()
  await page.addInitScript(() => localStorage.setItem('cc2-fixture-preferences', '{"language":"en","theme":"dark"}'))
  const errors = []
  page.on('pageerror', e => errors.push(e.message))
  await page.goto(demo.url + '#console')
  const card = page.locator('.cc2-console-custom')
  const input = card.getByLabel('Button label')
  const gcode = card.getByLabel('G-code lines')
  const confirm = page.getByRole('button', { name: 'Confirm', exact: true })
  const commands = () => page.evaluate(() => window.__CC2_PREVIEW.consoleCommands || [])
  const complete = success =>
    page.evaluate(ok => Object.assign(window.__CC2_PREVIEW.consoleJob, { busy: false, completed: true, success: ok }), success)

  await card.getByRole('status').getByText('Some preferences could not be loaded. The original file was kept on the printer.').waitFor()
  await card.getByRole('button', { name: 'Add button' }).click()
  await input.fill('Temperatures')
  await gcode.fill('M105')
  await card.getByRole('button', { name: 'Save button' }).click()
  const saved = card.getByRole('button', { name: 'Temperatures', exact: true })
  await saved.waitFor()
  assert.equal(await card.getByText('Some preferences could not be loaded. The original file was kept on the printer.').count(), 0)
  assert(await saved.isDisabled())

  await card.getByRole('button', { name: 'Edit button' }).click()
  await input.fill('Read printer')
  await gcode.fill('M105\n; comment\nM114')
  await card.getByRole('button', { name: 'Save button' }).click()
  const edited = card.getByRole('button', { name: 'Read printer' })
  await edited.waitFor()
  await page.getByRole('button', { name: 'Unlock console', exact: true }).click()
  await confirm.click()
  await edited.click()
  assert.deepEqual(await commands(), [])
  await confirm.click()
  await page.waitForFunction(() => window.__CC2_PREVIEW.consoleCommands?.length === 1)
  assert.deepEqual(await commands(), ['M105'])
  const consoleIdentity = await page.evaluate(async () => {
    const plain = await (await fetch('/api/console')).json()
    const since = await (await fetch('/api/console?since=1:0')).json()
    return [plain.instance, since.instance]
  })
  assert.deepEqual(consoleIdentity, [undefined, '00000000000000a1'])
  await complete(true)
  await page.waitForFunction(() => window.__CC2_PREVIEW.consoleCommands?.length === 2)
  await complete(true)
  await page.waitForFunction(() => Array.from(document.querySelectorAll('.cc2-console-custom button')).some(b => b.textContent.trim() === 'Read printer' && !b.disabled))
  assert.deepEqual(await commands(), ['M105', 'M114'])

  await edited.click()
  await confirm.click()
  await page.waitForFunction(() => window.__CC2_PREVIEW.consoleCommands?.length === 3)
  await complete(false)
  await page.getByText('Saved command stopped before completion. Check the console output.', { exact: true }).waitFor()
  assert.deepEqual(await commands(), ['M105', 'M114', 'M105'])

  await card.getByRole('button', { name: 'Remove button' }).click()
  await edited.waitFor({ state: 'hidden' })
  assert.deepEqual(await page.evaluate(() => window.__CC2_PREVIEW.customButtons.buttons), [])
  assert.deepEqual(errors, [])
  console.log('PASS: custom console add, edit, remove, unlock, confirm, multiline sequencing and refusal')
} finally {
  await browser.close()
  await demo.cleanup()
}
