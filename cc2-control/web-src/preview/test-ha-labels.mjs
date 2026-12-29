// Check the production Vite transform against every English source key and value.
import { readFile, readdir, stat } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import assert from 'node:assert/strict'
import { loadConfigFromFile } from 'vite'
const web = fileURLToPath(new URL('../', import.meta.url))
const loaded = await loadConfigFromFile({ command: 'build', mode: 'production' }, path.join(web, 'vite.config.ts'))
const packer = loaded.config.plugins.find(p => p.name === 'cc2-bundled-english')
const js = packer.load.call({ addWatchFile() {} }, '\0cc2-english')
const { default: en } = await import('data:text/javascript;base64,' + Buffer.from(js).toString('base64'))
const source = path.join(web, 'public/locales')
const load = async file => JSON.parse(await readFile(file, 'utf8'))
assert.deepEqual({ ...en }, await load(path.join(source, 'en.json')))
const out = path.join(web, '../web')
const locales = (await readdir(source)).filter(f => f.endsWith('.json'))
let maxBytes = 0
for (const name of locales) {
  const built = path.join(out, 'locales', name)
  const values = await load(built)
  assert.deepEqual(values, await load(path.join(source, name)))
  for (const key of ['ha.share', 'ha.open', 'ha.profile', 'ha.retry', 'ha.clock']) assert.ok(values[key]?.length)
  maxBytes = Math.max(maxBytes, (await stat(built)).size)
}
const html = await readFile(path.join(out,'index.html'))
assert.ok(html.includes('homeassistant') || html.includes('/api/ha-mqtt'))
assert.ok(maxBytes <= 240*1024 && html.length <= 940*1024)
console.log(JSON.stringify({english:Object.keys(en).length,locales:locales.length,maxBytes,index:html.length}))
