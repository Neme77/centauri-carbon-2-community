// Test only the new mixed-catalog path. No network or production signing key.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { generateKeyPairSync, verify } from 'node:crypto'
import { copyFileSync, mkdtempSync, mkdirSync, existsSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = fileURLToPath(new URL('../', import.meta.url))
const dir = mkdtempSync(join(tmpdir(), 'cc2-45se-'))
const signer = 'installer/sign-catalog.mjs'
const index = join(dir, 'input.json')
const key = join(dir, 'test.pem')
const out = join(dir, 'test.cc2catalog')
const cases = []
const check = (name, data, error, args = ['--check'], base = root) => {
  writeFileSync(index, JSON.stringify(data))
  const run = spawnSync(process.execPath, [join(base, signer), index, ...args], {encoding:'utf8', windowsHide:true})
  if (run.error) throw run.error
  if (error) {
    assert.equal(run.status, 1, name)
    assert.match(run.stderr, error, name)
  } else {
    assert.equal(run.status, 0, name + '\n' + run.stderr)
    assert.match(run.stdout, args[0] === '--check' ? /^CATALOG_CHECK_ONLY/ : /^Signed update index/)
  }
  cases.push(name)
}
const url = 'https://github.com/Neme77/centauri-carbon-2-community/releases/download/'
const a = {channel:'stable-45se-cc2', firmware:'4.5', from:'1.2.45', version:'1.2.46',
  url:url+'lab/CC2_Control_1.2.46_45SE_Panel_Update.cc2update', notes:'CC2 test', size:7352320}
const b = {...a, channel:'stable-45se-cc2l', url:a.url.replace('CC2_', 'CC2L_'), notes:'CC2L test'}
const rows = (...releases) => ({schema:1, expires:Math.floor(Date.now()/1000)+3600, releases})
const universal = {firmware:'4.4', version:'1.2.30', channel:'stable', notes:'Universal',
  size:31283607, url:url+'CC2-Control-1.2.30-V4.4.4-Universal/CC2-Control-1.2.30-Universal.cc2update'}
const uds = {...universal, channel:'canvas-uds'}
const old = {...a, channel:'stable-r426-cc2', from:'1.2.40', url:a.url.replace('_45SE_', '_R426_')}
const mixed = rows(uds, universal, old, b, a)
const invalid = /Invalid release|Incompatible or ambiguous/
try {
  check('mixed legacy, R426, CC2L and CC2', mixed)
  check('numeric ordering', rows({...a,from:'1.2.99',version:'1.2.100',url:a.url.replace('1.2.46','1.2.100')}))
  for (const [name, patch] of Object.entries({
    'cross-model CC2':{url:b.url}, 'cross-model CC2L':{channel:b.channel},
    'wrong firmware':{firmware:'4.4'}, 'generic stable':{channel:'stable'},
    'unknown channel':{channel:'stable-45se-cc2x'}, 'R426 asset':{url:old.url},
    'R426 row':{channel:old.channel}, 'pre-Stable':{from:'1.2.44'}, 'missing source':{from:undefined},
    'same version':{from:a.version}, 'downgrade':{from:'1.2.47'},
    'non-canonical version':{from:'1.2.045'}, 'wrong filename version':{version:'1.2.47'},
    'private filename':{url:a.url.replace('Panel_Update','PRIVATE')},
    'untrusted host':{url:a.url.replace('github.com','test.invalid')},
    'oversize URL':{url:a.url.replace('lab/', 'x'.repeat(1100)+'/')},
    'dot path':{url:a.url.replace('lab/','../')},
    'oversize package':{size:33555541}, 'undersize package':{size:1107}
  })) check(name, rows({...a,...patch}), invalid)
  check('ambiguous release', rows(a,{...a,url:a.url.replace('lab/', 'other/')}), invalid)
  check('reused URL', rows({...a,version:'1.2.47',url:a.url.replace('46','47')},
    {...a,from:'1.2.46',version:'1.2.47',url:a.url.replace('46','47')}), /Duplicate release URL/)
  check('no 45SE asset for legacy clients',rows({...universal,url:b.url}), /legacy channel/)
  check('same legacy row twice', rows(universal,universal,a), /Duplicate release URL/)
  check('changed legacy notes', rows(universal,{...uds,notes:'conflict'},b), /Duplicate release URL/)
  check('third legacy row',rows(universal,uds,universal,a), /Duplicate release URL/)
  check('expired mixed index', {...mixed,expires:1}, /expired/)
  check('ninth entry',rows(...Array(9).fill(a)), /Invalid or expired/)
  check('UTF-8 byte budget',rows({...a,notes:'界'.repeat(1750)},{...b,notes:'界'.repeat(1750)}), /exceeds/)
  const pair = generateKeyPairSync('ed25519')
  writeFileSync(key,pair.privateKey.export({format:'pem',type:'pkcs8'}),{mode:0o600,flag:'wx'})
  check('production rejects temporary key',mixed,/Wrong release signing key/,[key,out])
  assert(!existsSync(out))
  for (const folder of ['installer','updater']) mkdirSync(join(dir,folder))
  for (const file of [signer,'FIRMWARE_VERSION','updater/r426-channel.json','updater/45se-channel.json'])
    copyFileSync(join(root,file),join(dir,file))
  const pub = pair.publicKey.export({type:'spki',format:'der'}).subarray(-32)
  writeFileSync(join(dir,'updater/trusted-key.json'), JSON.stringify({algorithm:'Ed25519',public_key:pub.toString('hex')}))
  check('disposable test signature',mixed,null,[key,out],dir)
  const data = readFileSync(out)
  assert.equal(data.subarray(0,8).toString(),'CC2CAT1\n')
  const authentic = buf => verify(null,Buffer.concat([buf.subarray(0,8),buf.subarray(72)]),pair.publicKey,buf.subarray(8,72))
  assert(authentic(data))
  assert.deepEqual(JSON.parse(data.subarray(72)),mixed)
  const bad = Buffer.from(data)
  bad[bad.length-2] ^= 1
  assert(!authentic(bad))
  cases.push('tampering detected')
  check('cannot overwrite',mixed,/EEXIST/,[key,out],dir)
  assert.deepEqual(readFileSync(out),data)
  console.log(JSON.stringify({passed:cases.length,cases}))
} finally {
  rmSync(dir,{recursive:true,force:true})
}
