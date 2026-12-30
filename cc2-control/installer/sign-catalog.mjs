import { createPrivateKey, createPublicKey, sign } from 'node:crypto'
import { readFile, writeFile } from 'node:fs/promises'
import { isDeepStrictEqual } from 'node:util'

const [input, keyPath, output] = process.argv.slice(2)
const checkOnly = keyPath === '--check' && !output
if (!input || !keyPath || (!output && !checkOnly)) throw Error('Usage: node sign-catalog.mjs INDEX.json [--check | PRIVATE-KEY.pem INDEX.cc2catalog]')
const index = JSON.parse(await readFile(input, 'utf8'))
const firmware = (await readFile(new URL('../FIRMWARE_VERSION', import.meta.url), 'utf8')).trim()
// The two firmware bases use different worker identities and package names.
// Only the explicitly listed channels can select a profile.
const version = /^\d{1,6}\.\d{1,6}\.\d{1,6}$/
const profiles = new Map()
for (const base of ['r426', '45se']) {
  const profile = JSON.parse(await readFile(new URL('../updater/' + base + '-channel.json', import.meta.url), 'utf8'))
  if (profile.family !== firmware || typeof profile.firstPanel !== 'string' || !version.test(profile.firstPanel))
    throw Error('Invalid catalog profile: ' + base)
  for (const model of ['cc2', 'cc2l'])
    profiles.set('stable-' + base + '-' + model, { ...profile, base, model })
}
if (index.schema !== 1 || !Array.isArray(index.releases) || index.releases.length > 8 ||
    !Number.isSafeInteger(index.expires) || index.expires <= Date.now() / 1000)
  throw Error('Invalid or expired update index')
// The published 4.4 Universal package is shared by exactly two legacy rows.
// Never share URLs across models, source versions or firmware families.
const universal44 = 'https://github.com/Neme77/centauri-carbon-2-community/releases/download/' +
  'CC2-Control-1.2.30-V4.4.4-Universal/CC2-Control-1.2.30-Universal.cc2update'
const rows = new Set(), urls = new Map()
const order = v => v.split('.').map(part => part.padStart(6, '0')).join('')
for (const release of index.releases) {
  const legacy = release.firmware === '4.4' && ['stable','canvas-uds'].includes(release.channel)
  const profile = profiles.get(release.channel)
  if (typeof release.version !== 'string' || !version.test(release.version) ||
      typeof release.url !== 'string' || typeof release.channel !== 'string' ||
      !(legacy || (profile && firmware === profile.family && release.firmware === firmware)) ||
      !/^https:\/\/github\.com\/Neme77\/centauri-carbon-2-community\/releases\/download\/[A-Za-z0-9._-]+\/[A-Za-z0-9._-]+\.cc2update$/.test(release.url) ||
      !Number.isSafeInteger(release.size) || release.size < 1108 || release.size > 33555540 ||
      typeof release.notes !== 'string' || release.notes.length > 2048)
    throw Error('Invalid release: only firmware-qualified application packages are accepted')
  if (legacy && /_(?:45SE|R426)_Panel_Update\.cc2update$/i.test(release.url))
    throw Error('Model-specific package on a legacy channel')
  if (profile) {
    const { base, model, firstPanel } = profile
    const id = [release.channel, release.from, order(release.version)].join('/')
    if (typeof release.from !== 'string' || !version.test(release.from) ||
        order(release.from) < order(firstPanel) || order(release.from) >= order(release.version) ||
        (base === '45se' && [release.from, release.version].some(v => /(?:^|\.)0\d/.test(v))) ||
        release.url.length >= 1100 || /\/\.{1,2}\//.test(release.url) ||
        !release.url.endsWith('/' + model.toUpperCase() + '_Control_' + release.version + '_' + base.toUpperCase() + '_Panel_Update.cc2update') ||
        rows.has(id))
      throw Error('Incompatible or ambiguous release: ' + release.channel)
    rows.add(id)
  }
  if (urls.has(release.url)) {
    const first = urls.get(release.url)
    if (!legacy || !first || first.channel === release.channel ||
        release.url !== universal44 || release.version !== '1.2.30' || release.size !== 31283607 ||
        !isDeepStrictEqual(first, { ...release, channel: first.channel }))
      throw Error('Duplicate release URL')
    urls.set(release.url, null) // no third occurrence
  } else urls.set(release.url, release)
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
if (key.asymmetricKeyType !== 'ed25519' || trusted.algorithm !== 'Ed25519' || publicHex !== trusted.public_key)
  throw Error('Wrong release signing key')
const magic = Buffer.from('CC2CAT1\n')
await writeFile(output, Buffer.concat([magic, sign(null, Buffer.concat([magic, payload]), key), payload]), { flag: 'wx' })
console.log('Signed update index:', output)
