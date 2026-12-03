import assert from 'node:assert/strict'
import { mkdir, writeFile } from 'node:fs/promises'
import path from 'node:path'
import { chromium } from 'playwright'
import { fixture, launchOptions, root } from './fixture.mjs'
const setup = `{
 const s=window.__CC2_PREVIEW;
 const tracking=localStorage.getItem('canvas-layout-tracking')==='on';
 s.trays.forEach((t,i)=>Object.assign(t,{status:1,filament_name:'PLA',filament_type:'PLA',filament_color:['#000000','#FF8A3D','#48A7FA','#F5F5F5'][i]}));
 s.spoolLibrary={available:true,enabled:tracking,revision:1,canvas:true,active_tray:-1,job:{active:false,slots:[]},log:[],
 slots:[0,1,2,3,4].map(i=>({slot:i,spool:i<4?'spool-'+i:'',question:'',last:'',printer:null})),
 spools:[0,1,2,3].map(i=>({id:'spool-'+i,name:['ELEGOO PLA nero','PLA Arancio','ELEGOO PLA blu','PLA bianco'][i],brand:'ELEGOO',material:'PLA',color:s.trays[i].filament_color,net:1000,remaining:[986,953,990,1014][i],archived:false}))};
}`

const demo = await fixture(setup + `
{ const previousFetch = window.fetch;
  window.fetch = (input, options) => String(input).endsWith('/api/external-filament')
    ? Promise.resolve(new Response(JSON.stringify({ available:true, idle:true, experiment:true, source:'canvas', can_select:true, filament:{ type:'PLA', manufacturer:'ELEGOO', color:'#ffffff' } }), { headers:{'Content-Type':'application/json'} }))
    : previousFetch(input, options);
}`)
const browser = await chromium.launch(launchOptions)
const output = process.env.CC2_EMBER_SCREENSHOTS || path.join(root, '../build/ember-canvas')
await mkdir(output, { recursive: true })
const results = []
try {
  for (const width of [1600, 390]) {
    const page = await browser.newPage({ viewport: { width, height: 1100 } })
    await page.addInitScript(() => {
      localStorage.setItem('canvas-layout-tracking', 'on')
      localStorage.setItem('cc2-fixture-preferences', JSON.stringify({ language: 'it', theme: 'ember' }))
    })
    await page.goto(demo.url + '#canvas')
    const pick = n => page.locator(`[data-canvas-slot="${n}"] .cc2-canvas-slot-pick`)
    await page.locator('[data-canvas-slot="0"]').getByText('986 g', { exact: true }).waitFor()
    await page.screenshot({ path: path.join(output, `ember-${width}.png`), fullPage: true })
    for (const n of [0, 1, 2, 3, 0]) {
      if (n === 2) { await pick(n).focus(); await page.keyboard.press('Enter') }
      else await pick(n).click()
      await page.waitForFunction(n => document.querySelector(`[data-canvas-slot="${n}"] .cc2-canvas-slot-pick`).getAttribute('aria-pressed') === 'true', n)
      const style = await pick(n).evaluate(e => { const s = getComputedStyle(e); return { background: s.backgroundColor, image: s.backgroundImage } })
      assert.equal(style.background, 'rgba(0, 0, 0, 0)', `Ember selected slot ${n + 1} must stay transparent: ${JSON.stringify(style)}`)
      assert.equal(style.image, 'none')
      await page.locator(`[data-canvas-slot="${n}"] [data-canvas-spool-name]`).waitFor({ state: 'visible' })
    }
    const source = page.getByRole('button', { name: 'Canvas', exact: true })
    assert(await source.evaluate(e => e.classList.contains('bg-cyan')))
    const background = await source.evaluate(e => getComputedStyle(e).backgroundColor)
    assert.equal(background, 'rgb(255, 138, 61)', 'the selected feed-source keeps its accent background and dark-text contrast')
    assert.deepEqual(await page.evaluate(() => window.__CC2_PREVIEW.commands), [], 'selection sends no printer commands')
    results.push({ width, selectedSlots: 4, keyboard: true, transparentOverlay: true, sourceBackground: background })
    await page.screenshot({ path: path.join(output, `ember-${width}-passed.png`), fullPage: true })
    await page.close()
  }
  await writeFile(path.join(output, 'validation.json'), JSON.stringify(results, null, 2))
  console.log('PASS Ember: all four slot selections, keyboard selection, transparent overlay and feed-source contrast on desktop/mobile; no printer commands')
} finally { await browser.close(); await demo.cleanup() }
