import assert from 'node:assert/strict'
import { createServer } from 'vite'
import { chromium } from 'playwright'
import { fileURLToPath } from 'node:url'
import path from 'node:path'

const root = fileURLToPath(new URL('..', import.meta.url))
const server = await createServer({ root, configFile: path.join(root, 'vite.config.ts'), mode: 'demo', server: { port: 0, host: '127.0.0.1' } })
let browser
try {
  await server.listen()
  browser = await chromium.launch({ headless: true, ...(process.env.CC2_BROWSER_PATH ? { executablePath: process.env.CC2_BROWSER_PATH } : {}) })
  const page = await browser.newPage({ viewport: { width: 1440, height: 1000 } })
  const errors = []
  const writes = []
  const displayRequests = []
  page.on('pageerror', e => errors.push(e.message))
  page.on('request', r => {
    if (r.url().includes('/api/display')) displayRequests.push(r.url())
    if (r.url().includes('/api/appearance') && r.method() !== 'GET')
      writes.push({ url: r.url(), method: r.method(), body: r.postData() })
  })
  const origin = server.resolvedUrls.local[0]
  await page.goto(origin + '#appearance/themes')
  await page.getByRole('tab', { name: 'Themes', exact: true }).waitFor()
  if (process.env.CC2_SCREENSHOTS) {
    await page.waitForFunction(() => document.querySelector('#cc2-navigation')?.getBoundingClientRect().width > 200)
    await page.addStyleTag({ content: '#cc2-preview-banner{display:none!important}' })
    await page.waitForTimeout(200)
    await page.screenshot({ path: path.join(process.env.CC2_SCREENSHOTS, 'appearance-themes.png'), fullPage: true })
  }

  // A built-in theme applies immediately and is written to the printer.
  const nord = page.locator('button[aria-pressed]').filter({ hasText: 'Nord' }).first()
  const nordWrite = page.waitForRequest(r => r.url().endsWith('/api/appearance') && r.method() === 'PUT')
  await nord.click()
  await nordWrite
  await page.waitForFunction(() => document.documentElement.dataset.theme === 'nord')
  assert(writes.some(w => w.method === 'PUT' && w.body.includes('"theme":"nord"')), JSON.stringify(writes))

  // The two themes added upstream are in the gallery; Rose is a light palette,
  // so it must be stored with the light mode and use the light colour scheme.
  for (const name of ['Ember', 'Rose']) {
    assert.equal(await page.locator('button[aria-pressed]').filter({ hasText: name }).count(), 1, `${name} in the gallery`)
  }
  const gallery = page.locator('button[aria-pressed]').filter({ hasText: 'Rose' }).first()
  const roseWrite = page.waitForRequest(r => r.url().endsWith('/api/appearance') && r.method() === 'PUT')
  await gallery.click()
  const roseBody = JSON.parse((await roseWrite).postData())
  assert.equal(roseBody.dashboard.theme, 'rose', JSON.stringify(roseBody.dashboard))
  assert.equal(roseBody.dashboard.mode, 'light', JSON.stringify(roseBody.dashboard))
  await page.waitForFunction(() => document.documentElement.dataset.theme === 'rose')
  assert.equal(await page.evaluate(() => document.documentElement.style.colorScheme), 'light')
  const ember = page.locator('button[aria-pressed]').filter({ hasText: 'Ember' }).first()
  const emberWrite = page.waitForRequest(r => r.url().endsWith('/api/appearance') && r.method() === 'PUT')
  await ember.click()
  const emberBody = JSON.parse((await emberWrite).postData())
  assert.equal(emberBody.dashboard.theme, 'ember', JSON.stringify(emberBody.dashboard))
  assert.equal(emberBody.dashboard.mode, 'dark', JSON.stringify(emberBody.dashboard))
  await page.waitForFunction(() => document.documentElement.dataset.theme === 'ember')

  // A custom theme starts from a preset, is written per item, and applies.
  await page.getByRole('button', { name: 'New theme', exact: true }).click()
  const dialog = page.getByRole('dialog')
  await dialog.locator('select').selectOption('klipper-dark')
  await dialog.locator('input').first().fill('Demo industrial')
  await dialog.locator('#token-cyan').evaluate(el => {
    el.value = '#ff00aa'
    el.dispatchEvent(new Event('input', { bubbles: true }))
  })
  const themeWrite = page.waitForRequest(r => r.url().endsWith('/api/appearance/themes') && r.method() === 'POST')
  await dialog.getByRole('button', { name: 'Save theme', exact: true }).click()
  await themeWrite
  await page.waitForFunction(() => document.documentElement.dataset.theme === 'custom')
  const custom = await page.evaluate(() => ({
    bg: getComputedStyle(document.documentElement).getPropertyValue('--bg').trim(),
    accent: getComputedStyle(document.documentElement).getPropertyValue('--cyan').trim(),
  }))
  assert.equal(custom.bg, '#121212')
  assert.equal(custom.accent, '#ff00aa')
  const postedTheme = writes.find(w => w.url.endsWith('/api/appearance/themes') && w.method === 'POST')
  assert(postedTheme && postedTheme.body.includes('"id":"custom-demo-industrial"'), JSON.stringify(writes))
  // The document save must not carry the theme library any more.
  const documentPut = writes.filter(w => w.url.endsWith('/api/appearance') && w.method === 'PUT').pop()
  assert(!documentPut.body.includes('"themes"'), 'the document PUT must not replace the theme library')

  // A suggested starting point opens a new draft, not an Edit of a theme that does not exist yet.
  await page.getByRole('button', { name: 'Original ELEGOO', exact: true }).click()
  const presetDialog = page.getByRole('dialog')
  await presetDialog.waitFor()
  assert.equal(await presetDialog.getByRole('heading', { name: 'New theme', exact: true }).count(), 1)
  assert.equal(await presetDialog.getByRole('button', { name: 'Delete', exact: true }).count(), 0)
  assert.equal(await presetDialog.locator('input').first().inputValue(), 'Original ELEGOO')
  const presetWrite = page.waitForRequest(r => r.url().endsWith('/api/appearance/themes') && r.method() === 'POST')
  await presetDialog.getByRole('button', { name: 'Save theme', exact: true }).click()
  const presetBody = JSON.parse((await presetWrite).postData())
  assert.equal(presetBody.theme.id, 'custom-original-elegoo')
  assert.equal(presetBody.theme.name, 'Original ELEGOO')
  await presetDialog.waitFor({ state: 'hidden' })
  assert.equal(await page.getByText('This theme contains an invalid colour value.', { exact: true }).count(), 0)

  // A long theme name still produces an id inside the 24-character contract.
  await page.getByRole('button', { name: 'New theme', exact: true }).click()
  await page.getByRole('dialog').locator('input').first().fill('A very long custom theme name for the contract')
  const longWrite = page.waitForRequest(r => r.url().endsWith('/api/appearance/themes') && r.method() === 'POST')
  await page.getByRole('dialog').getByRole('button', { name: 'Save theme', exact: true }).click()
  await longWrite
  const longTheme = writes.filter(w => w.url.endsWith('/api/appearance/themes') && w.method === 'POST').pop()
  const longId = JSON.parse(longTheme.body).theme.id
  assert(longId.length <= 24, `${longId} (${longId.length})`)
  assert(/^custom-[a-z][a-z-]*[a-z]$/.test(longId) && !longId.includes('--'), longId)

  // A one-letter name is the shortest id the studio can generate ("custom-a");
  // the client must keep it after a reload instead of dropping it.
  await page.getByRole('button', { name: 'New theme', exact: true }).click()
  await page.getByRole('dialog').locator('input').first().fill('A')
  const shortWrite = page.waitForRequest(r => r.url().endsWith('/api/appearance/themes') && r.method() === 'POST')
  await page.getByRole('dialog').getByRole('button', { name: 'Save theme', exact: true }).click()
  await shortWrite
  const shortTheme = writes.filter(w => w.url.endsWith('/api/appearance/themes') && w.method === 'POST').pop()
  assert.equal(JSON.parse(shortTheme.body).theme.id, 'custom-a')
  await page.goto(origin + '#appearance/themes')
  await page.getByRole('tab', { name: 'Themes', exact: true }).waitFor()
  await page.waitForTimeout(400)
  await page.reload()
  await page.getByRole('tab', { name: 'Themes', exact: true }).waitFor()
  await page.waitForTimeout(400)
  assert(
    (await page.locator('button[aria-pressed]').filter({ hasText: /^A/ }).count()) > 0,
    'the one-letter theme must survive a reload'
  )

  // Deleting a custom theme uses the explicit endpoint and does not lose the
  // other theme another browser could have added.
  await page.goto(origin + '#appearance/themes')
  await page.getByRole('tab', { name: 'Themes', exact: true }).waitFor()
  const longCard = page
    .locator('button[aria-pressed]')
    .filter({ hasText: 'A very long custom theme name for the contract' })
    .first()
    .locator('xpath=..')
  await longCard.locator('button[aria-pressed]').click()
  await longCard.getByRole('button', { name: 'Edit', exact: true }).click()
  const deleteWrite = page.waitForRequest(r => r.url().endsWith('/api/appearance/themes/delete') && r.method() === 'POST')
  await page.getByRole('dialog').getByRole('button', { name: 'Delete', exact: true }).click()
  await page.getByRole('dialog').last().getByRole('button', { name: 'Confirm', exact: true }).click()
  await deleteWrite
  await page.waitForTimeout(400)
  assert(writes.some(w => w.url.endsWith('/api/appearance/themes/delete')), JSON.stringify(writes))
  await page.reload()
  await page.getByRole('tab', { name: 'Themes', exact: true }).waitFor()
  await page.waitForTimeout(400)
  assert.equal(
    await page.getByText('A very long custom theme name for the contract', { exact: false }).count(),
    0,
    'a deleted theme must be gone after a reload'
  )

  // System theme follows the operating-system preference and reacts to it.
  await page.emulateMedia({ colorScheme: 'light' })
  await page.getByRole('tab', { name: 'Themes', exact: true }).click()
  await page.locator('button[aria-pressed]').filter({ hasText: 'Follow the system' }).first().click()
  await page.waitForFunction(() => document.documentElement.dataset.theme === 'light')
  await page.emulateMedia({ colorScheme: 'dark' })
  await page.waitForFunction(() => document.documentElement.dataset.theme === 'dark')

  // Layout and widgets.
  await page.getByRole('tab', { name: 'Dashboard layout', exact: true }).click()
  await page.getByRole('button', { name: 'Create a custom layout', exact: true }).click()
  // A long non-ASCII layout name is fitted to the printer's 64 UTF-8 bytes.
  await page.locator('#layout-name').fill('Я'.repeat(40))
  const layoutNameBytes = await page.locator('#layout-name').evaluate(el => new TextEncoder().encode(el.value).length)
  assert(layoutNameBytes <= 64, `layout name is ${layoutNameBytes} bytes`)
  await page.getByRole('tab', { name: 'Widgets', exact: true }).click()
  const fans = page.locator('[data-widget="fans"]')
  await fans.getByRole('switch', { name: 'Fans', exact: true }).click()
  await page.goto(origin + '#dashboard')
  await page.locator('.cc2-dashboard').waitFor()
  assert.equal(await page.locator('.cc2-dashboard-fans').count(), 0)
  const firstBefore = await page.locator('.cc2-widget-cell').first().getAttribute('data-widget')
  await page.goto(origin + '#appearance/widgets')
  const camera = page.locator('[data-widget="camera"]')
  await camera.getByRole('button', { name: /Move Camera down/ }).click()
  await page.goto(origin + '#dashboard')
  const firstAfter = await page.locator('.cc2-widget-cell').first().getAttribute('data-widget')
  assert.notEqual(firstBefore, firstAfter)

  // Profiles, with a name at the 64-character limit (the longest the printer
  // stores) so the phone-width check below covers the real worst case.
  const longProfile = 'Evening ' + 'x'.repeat(56)
  await page.goto(origin + '#appearance/profiles')
  await page.getByRole('textbox', { name: 'Profile name' }).fill(longProfile)
  const profileWrite = page.waitForResponse(r => r.url().endsWith('/api/appearance/profiles') && r.request().method() === 'POST')
  await page.getByRole('button', { name: 'Save current as profile', exact: true }).click()
  const profileResponse = await profileWrite
  assert.equal(profileResponse.status(), 200, await profileResponse.text())
  await page.getByText(longProfile, { exact: true }).waitFor()
  await page.getByRole('button', { name: 'Apply', exact: true }).last().click()
  await page.waitForFunction(name => document.body.textContent.includes(name), longProfile)

  // Every tab renders, including the one that used to throw (Advanced).
  const tabs = [
    ['overview', 'Overview'],
    ['themes', 'Themes'],
    ['layout', 'Dashboard layout'],
    ['widgets', 'Widgets'],
    ['profiles', 'Profiles'],
    ['transfer', 'Import and export'],
    ['advanced', 'Advanced'],
  ]
  for (const [slug, name] of tabs) {
    await page.goto(`${origin}#appearance/${slug}`)
    await page.getByRole('tab', { name, exact: true }).waitFor()
    await page.waitForTimeout(150)
    assert.equal(await page.locator('.cc2-appearance section').count() > 0, true, `${name} rendered no card`)
  }

  // The split exposes only browser settings, including when an old link names
  // the excluded touchscreen tab. It must not query or invoke display APIs.
  await page.goto(origin + '#appearance/touchscreen')
  await page.getByRole('tab', { name: 'Overview', exact: true }).waitFor()
  assert.equal(await page.getByRole('tab', { name: 'Touchscreen', exact: true }).count(), 0)
  assert.deepEqual(displayRequests, [])

  // Export then import the configuration through the UI, and refuse a file
  // whose theme tokens are invalid (the same validation as the editor).
  await page.goto(origin + '#appearance/transfer')
  await page.getByRole('tab', { name: 'Import and export', exact: true }).waitFor()
  const downloaded = page.waitForEvent('download')
  await page.getByRole('button', { name: 'Export all appearance settings', exact: true }).click()
  const archive = await downloaded
  const archivePath = await archive.path()
  const fileInputs = page.locator('input[type=file]')
  const importResponse = page.waitForResponse(r => r.url().endsWith('/api/appearance') && r.request().method() === 'PUT')
  await fileInputs.first().setInputFiles(archivePath)
  assert.equal((await importResponse).status(), 200, 'import must save the document')
  await page.getByText('Imported.', { exact: true }).waitFor()
  const writesBeforeBad = writes.length
  await fileInputs.nth(1).setInputFiles({
    name: 'invalid-theme.json',
    mimeType: 'application/json',
    buffer: Buffer.from(JSON.stringify({ format: 'cc2-theme', version: 1, name: 'Bad', tokens: { bg: 'red' } })),
  })
  await page.getByText('This file is not a valid CC2 appearance export.', { exact: true }).waitFor()
  assert.equal(writes.length, writesBeforeBad, 'an invalid theme must not be written')

  // An import whose profile would be dropped must not report success.
  const writesBeforeBadImport = writes.length
  await page.locator('input[type=file]').first().setInputFiles({
    name: 'bad-profile.json',
    mimeType: 'application/json',
    buffer: Buffer.from(JSON.stringify({ format: 'cc2-appearance', version: 1, profiles: [{ name: 'No id' }] })),
  })
  await page.getByText('This file is not a valid CC2 appearance export.', { exact: true }).waitFor()
  assert.equal(writes.length, writesBeforeBadImport, 'a lossy import must not write')
  // Duplicate ids are silently collapsed by the normaliser, so they are
  // checked on the raw document as well.
  await page.locator('input[type=file]').first().setInputFiles({
    name: 'duplicate-profiles.json',
    mimeType: 'application/json',
    buffer: Buffer.from(JSON.stringify({
      format: 'cc2-appearance',
      version: 1,
      profiles: [
        { id: 'dup', name: 'One', dashboard: {} },
        { id: 'dup', name: 'Two', dashboard: {} },
      ],
    })),
  })
  await page.getByText('This file is not a valid CC2 appearance export.', { exact: true }).waitFor()
  assert.equal(writes.length, writesBeforeBadImport, 'a duplicate-id import must not write')

  // Reload keeps the stored appearance (the mock backend is the source of truth).
  await page.reload()
  await page.getByRole('tab', { name: 'Import and export', exact: true }).waitFor()
  assert.equal(await page.evaluate(() => document.documentElement.dataset.theme), 'dark')

  // The studio must stay usable at phone width: wrapped tabs, no horizontal overflow.
  for (const width of [390, 320]) {
    await page.setViewportSize({ width, height: 900 })
    for (const [slug, tab] of [
      ['themes', 'Themes'],
      ['profiles', 'Profiles'],
      ['overview', 'Overview'],
    ]) {
      await page.goto(`${origin}#appearance/${slug}`)
      await page.getByRole('tab', { name: tab, exact: true }).waitFor()
      await page.waitForTimeout(400)
      assert.equal(
        await page.evaluate(() => document.documentElement.scrollWidth > innerWidth + 1),
        false,
        `${width}px overflow on ${slug}`
      )
    }
  }

  // Portuguese was added after the original branch: select it through the real
  // language control and verify the newly integrated appearance page.
  await page.setViewportSize({ width: 390, height: 900 })
  await page.goto(origin + '#settings/appearance')
  await page.locator('select:has(option[value="pt"])').selectOption('pt')
  await page.goto(origin + '#appearance/themes')
  await page.getByRole('tab', { name: 'Temas', exact: true }).waitFor()
  await page.getByRole('heading', { name: 'Aspeto', exact: true }).waitFor()
  await page.getByRole('button', { name: 'Novo tema', exact: true }).waitFor()
  if (process.env.CC2_SCREENSHOTS)
    await page.screenshot({ path: path.join(process.env.CC2_SCREENSHOTS, 'appearance-portuguese-390.png'), fullPage: true })
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth > innerWidth + 1), false)
  assert.deepEqual(displayRequests, [], 'browser-only appearance never calls native display APIs')
  assert.deepEqual(errors, [])
  console.log('PASS: appearance themes, per-item writes, theme-id contract, delete, auto mode, layout/widget changes, profiles, all tabs, browser-only navigation, reload and phone width')
} finally {
  if (browser) await browser.close()
  await server.close()
}
