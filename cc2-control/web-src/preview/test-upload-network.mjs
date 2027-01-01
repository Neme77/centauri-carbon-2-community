import {chromium} from 'playwright'
import {spawn, execFile} from 'node:child_process'
import {promisify} from 'node:util'
import {fileURLToPath} from 'node:url'
import path from 'node:path'
import {createServer} from 'node:net'
import {mkdir,mkdtemp,readFile,rm,writeFile} from 'node:fs/promises'
import {tmpdir} from 'node:os'
import assert from 'node:assert/strict'
const dir=await mkdtemp(tmpdir()+'/cc2-upload-browser-')
const folder='Projects/Parts #1'
await mkdir(path.join(dir,folder),{recursive:true})
await writeFile(path.join(dir,folder,'existing.gcode'),'G28\n')
const backend=fileURLToPath(new URL('../../',import.meta.url))
const binary=path.join(dir,'upload-server')
await promisify(execFile)('gcc',['-Os','-std=c11','-D_POSIX_C_SOURCE=200809L', '-DCC2_NETWORK_STATUS_LIBRARY','-pthread',`-I${path.join(backend,'third-party/yyjson')}`,path.join(backend,'tests/upload_http_fixture.c'),...['mqtt','console','control','panda','uds','network_status'].map(n=>path.join(backend,'src',n+'.c')),path.join(backend,'third-party/yyjson/yyjson.c'),'-lm','-o',binary])
const probe=createServer();await new Promise(r=>probe.listen(0,'127.0.0.1',r));const port=probe.address().port;await new Promise(r=>probe.close(r))
const proc=spawn(binary,[String(port),dir,path.join(backend,'web')])
const browser=await chromium.launch({headless:true,...(process.env.CC2_BROWSER_PATH?{executablePath:process.env.CC2_BROWSER_PATH,args:['--no-sandbox','--disable-gpu','--disable-software-rasterizer','--single-process','--no-zygote']}:{})})
try{
 const page=await browser.newPage();page.setDefaultTimeout(10000);await page.route('**/api/preferences',r=>r.fulfill({json:{language:'en',theme:'dark'}}))
 await page.goto(`http://127.0.0.1:${port}/#files`)
 const name='ECC2_0.4_3DBenchy_Elegoo PLA _0.2_41m50s(1).gcode'
 const buffer=process.env.CC2_UPLOAD_TEST_FILE?await readFile(process.env.CC2_UPLOAD_TEST_FILE):Buffer.alloc(4*1024*1024,'; test G-code\n')
 const destination = page.getByText('Destination',{exact:true}).locator('..')
 assert.equal(await destination.locator('select').count(),0)
 for (const target of ['',folder]) {
  if(target){
   await page.getByRole('button',{name:'Projects',exact:true}).click()
   await page.getByRole('button',{name:'Parts #1',exact:true}).click()
  }
  const label=target?'Internal memory / Projects / Parts #1':'Internal memory /'
  await destination.getByText(label,{exact:true}).waitFor()
  await page.locator('input[type=file]').setInputFiles({name,mimeType:'application/octet-stream',buffer})
  await page.getByRole('button',{name:'Upload G-code',exact:true}).click()
  const dialog=page.getByRole('dialog')
  assert((await dialog.innerText()).includes(label))
  const waiting=page.waitForResponse(r=>r.url().includes('/api/gcode-files/upload?'))
  await dialog.getByRole('button',{name:'Confirm',exact:true}).click()
  const response=await waiting;assert.equal(response.status(),201)
  assert.equal(new URL(response.url()).searchParams.get('folder'),target||null)
  assert.deepEqual(await readFile(path.join(dir,target,name)),buffer)
  if(target)await assert.rejects(readFile(path.join(dir,name)),{code:'ENOENT'})
  await page.getByRole('button',{name,exact:true}).click()
  await page.getByRole('button',{name:'Delete',exact:true}).last().click()
  const deleted=page.waitForResponse(r=>r.url().endsWith('/api/gcode-files/delete'))
  await page.getByRole('dialog').getByRole('button',{name:'Confirm',exact:true}).click()
  assert.equal((await deleted).status(),200)
  console.log('PASS: browser uploaded and deleted the file in',label)
 }
 // The same name again shows the server's refusal. The reset that hid it is
 // timing-dependent and does not occur on loopback; tests/test_file_ops.c
 // checks that the whole rejected body is read.
 for(const expected of [201,409]){
  await page.locator('input[type=file]').setInputFiles({name:'duplicate.gcode',mimeType:'application/octet-stream',buffer})
  await page.getByRole('button',{name:'Upload G-code',exact:true}).click()
  const waiting=page.waitForResponse(r=>r.url().includes('/api/gcode-files/upload?'))
  await page.getByRole('dialog').getByRole('button',{name:'Confirm',exact:true}).click()
  assert.equal((await waiting).status(),expected)
 }
 await page.getByText('Upload failed: File already exists').first().waitFor()
 console.log('PASS: same-name upload reports the conflict')
 await rm(path.join(dir,folder),{recursive:true})
 await page.locator('input[type=file]').setInputFiles({name:'missing-folder.gcode',mimeType:'application/octet-stream',buffer})
 await page.getByRole('button',{name:'Upload G-code',exact:true}).click()
 const refused=page.waitForResponse(r=>r.url().includes('/api/gcode-files/upload?'))
 await page.getByRole('dialog').getByRole('button',{name:'Confirm',exact:true}).click()
 assert.equal((await refused).status(),400)
 await page.getByText('Upload failed: The upload folder is unavailable. Refresh Files and choose a folder again.').first().waitFor()
 await assert.rejects(readFile(path.join(dir,'missing-folder.gcode')),{code:'ENOENT'})
 console.log('PASS: removed folder reports the error without writing to root')
}finally{await browser.close();proc.kill();await rm(dir,{recursive:true,force:true})}
