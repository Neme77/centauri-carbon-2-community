// Check the production Vite loader in isolation. No dev server or remote requests.
import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { loadConfigFromFile } from 'vite'

const root = fileURLToPath(new URL('..', import.meta.url))
const { config } = await loadConfigFromFile({ command: 'build', mode: 'production' }, path.join(root,'vite.config.ts'))
const plugin = config.plugins.find(p=>p?.name==='cc2-bundled-english')
const moduleId = plugin.resolveId('../../public/locales/en.json')
const code = plugin.load.call({addWatchFile() {}},moduleId)
const { default: en } = await import('data:text/javascript;base64,'+Buffer.from(code).toString('base64'))
const source = JSON.parse(await readFile(path.join(root,'public/locales/en.json'),'utf8'))
assert.deepEqual({...en},source)
console.log('PASS all',Object.keys(en).length,'English keys and values')
