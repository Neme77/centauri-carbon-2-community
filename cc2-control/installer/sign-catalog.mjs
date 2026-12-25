import { createPrivateKey, createPublicKey, sign } from 'node:crypto'
import { readFile, writeFile } from 'node:fs/promises'

const [input, keyPath, output] = process.argv.slice(2)
const checkOnly = keyPath === '--check' && !output
if (!input || !keyPath || (!output && !checkOnly)) throw Error('Usage: node sign-catalog.mjs INDEX.json [--check | PRIVATE-KEY.pem INDEX.cc2catalog]')
const index = JSON.parse(await readFile(input, 'utf8'))
const firmware = (await readFile(new URL('../FIRMWARE_VERSION', import.meta.url), 'utf8')).trim()
const r426 = JSON.parse(await readFile(new URL('../updater/r426-channel.json', import.meta.url), 'utf8'))
if (index.schema !== 1 || !Array.isArray(index.releases) || index.releases.length > 8 ||
    !Number.isSafeInteger(index.expires) || index.expires <= Date.now() / 1000)
  throw Error('Invalid or expired update index')
const rows = new Set(), urls = new Set()
const version = /^\d{1,6}\.\d{1,6}\.\d{1,6}$/
const order = v => v.split('.').map(part => part.padStart(6, '0')).join('')
for (const release of index.releases) {
  const legacy = release.firmware === '4.4' && ['stable','canvas-uds'].includes(release.channel)
  const model = /^stable-r426-(cc2l?)$/.exec(release.channel)?.[1]
  if (typeof release.version !== 'string' || !version.test(release.version) ||
      typeof release.url !== 'string' || typeof release.channel !== 'string' ||
      !(legacy || (firmware === r426.family && release.firmware === firmware && model)) ||
      !/^https:\/\/github\.com\/Neme77\/centauri-carbon-2-community\/releases\/download\/[A-Za-z0-9._-]+\/[A-Za-z0-9._-]+\.cc2update$/.test(release.url) ||
      !Number.isSafeInteger(release.size) || release.size < 1108 || release.size > 33555540 ||
      typeof release.notes !== 'string' || release.notes.length > 2048)
    throw Error('Invalid release: only firmware-qualified application packages are accepted')
  if (model) {
    const id = [release.channel, release.from, order(release.version)].join('/')
    if (typeof release.from !== 'string' || !version.test(release.from) ||
        order(release.from) < order(r426.firstPanel) || order(release.from) >= order(release.version) ||
        !release.url.endsWith('/' + model.toUpperCase() + '_Control_' + release.version + '_R426_Panel_Update.cc2update') ||
        rows.has(id) || urls.has(release.url))
      throw Error('Incompatible or ambiguous R4.26 release')
    rows.add(id)
  }
  if (urls.has(release.url)) throw Error('Duplicate release URL')
  urls.add(release.url)
}
const payload = Buffer.from(JSON.stringify(index))
if (payload.length > 8192) throw Error('Index exceeds the printer limit')
if (checkOnly) {
  console.log('CATALOG_CHECK_ONLY', index.releases.length, payload.length)
  process.exit(0)
}
const trusted = JSON.parse(await readFile(new URL('../updater/trusted-key.json', import.meta.url), 'utf8'))
const key = createPrivateKey(await readFile(keyPath))
const publicHex = createPublicKey(key).export({ type: 'spki', format: 'der' }).subarray(-32).toString('hex')
if (publicHex !== trusted.public_key) throw Error('Wrong release signing key')
const magic = Buffer.from('CC2CAT1\n')
await writeFile(output, Buffer.concat([magic, sign(null, Buffer.concat([magic, payload]), key), payload]), { flag: 'wx' })
console.log('Signed update index:', output)
