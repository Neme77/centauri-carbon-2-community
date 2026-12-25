import { loadConfigFromFile } from 'vite'
import { readFileSync } from 'node:fs'
import { deepStrictEqual } from 'node:assert'
const loaded=await loadConfigFromFile({command:'build', mode:'production'},'vite.config.ts')
const p=loaded.config.plugins.find(item=>item?.name==='cc2-bundled-english')
const name=p.resolveId('../../public/locales/en.json')
const code=p.load.call({addWatchFile(){}},name)
const en=(await import('data:text/javascript;base64,'+Buffer.from(code).toString('base64'))).default
const original=JSON.parse(readFileSync('public/locales/en.json','utf8'))
deepStrictEqual({...en},original)
console.log('PASS dictionary round-trip',Object.keys(en).length)
