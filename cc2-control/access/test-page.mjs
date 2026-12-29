// UI logic only. No browser, printer, network or credentials.
import fs from 'node:fs'
import vm from 'node:vm'
import crypto from 'node:crypto'
import assert from 'node:assert/strict'
const html = fs.readFileSync(new URL('./page.html', import.meta.url), 'utf8').replaceAll('\r\n','\n')
const c = fs.readFileSync(new URL('../src/panel_pages.h', import.meta.url), 'utf8')
const source = html.split('<script>')[1].split('</script>')[0]
assert.ok(c.includes('sha256-'+crypto.createHash('sha256').update(source).digest('base64')))
const embedded = Buffer.from(c.split('page[]={')[1].split('};')[0].trim().split(',').map(Number))
assert.equal(embedded.toString(),html.replace('@MODE@','0'))
assert.equal(+c.match(/out\[n\+(\d+)\]/)[1],Buffer.byteLength(html.split('@MODE@')[0]))
const fake = (mode,lang,protocol='https:') => {
 const elements = Object.fromEntries([...html.matchAll(/id="(\w+)"/g)].map(([,id])=>[id,{id,firstElementChild:{},hidden:true,value:''}]))
 const sent = []
 let dest=''
 const env={
  navigator:{language:lang},URL,TextEncoder,
  document:{querySelector:()=>({dataset:{mode}}),querySelectorAll:()=>[],getElementById:id=>elements[id],documentElement:{}},
  location:{protocol,href:protocol+'//127.0.0.1:8081/access',replace:to=>{dest=to}},
  confirm:()=>true,
  fetch:async(path,options)=>{sent.push({path,options});return {ok:true,json:async()=>({ok:true})}}
 }
 elements.form.reset=()=>{for(const element of Object.values(elements))element.value=''}
 const run=vm.createContext(env)
 vm.runInContext(source,run)
 return {e:elements,sent,do:op=>vm.runInContext('send("'+op+'")',run),dest:()=>dest}
}
for(const lang of ['en','it']){
 let a=fake(0,lang,'http:')
 assert.ok(a.e.form.hidden&&a.e.secure.href==='https://127.0.0.1:8443/access')
 await a.do('login')
 assert.equal(a.sent.length,0)
 a=fake(1,lang)
 assert.ok(!a.e.form.hidden&&a.e.current.hidden&&!a.e.fresh.hidden&&a.e.logout.hidden)
 a.e.next.value='Long password only in the mock'
 await a.do('enable')
 assert.equal(a.sent.length,0)
 a.e.copy.value=a.e.next.value
 a.e.lan.value='123456'
 await a.do('enable')
 assert.equal(a.sent[0].path,'/api/access/enable')
 assert.equal(a.sent[0].options.body,'\nLong password only in the mock')
 assert.equal(a.sent[0].options.headers['X-CC2-LAN'],'123456')
 assert.equal(a.e.next.value,'')
 a=fake(2,lang)
 assert.ok(a.e.confirm.hidden&&a.e.fresh.hidden&&!a.e.current.hidden&&a.e.logout.hidden)
 a.e.old.value='A test only password'
 await a.do('login')
 assert.equal(a.sent[0].options.headers['X-CC2-LAN'],undefined)
 assert.equal(a.sent[0].options.headers['X-CC2-Request'],'1')
 assert.equal(a.sent[0].options.body,'A test only password')
 assert.equal(a.dest(),'/')
 a=fake(3,lang)
 assert.ok(!a.e.disable.hidden&&!a.e.logout.hidden)
 a.e.old.value='A test only password'
 a.e.next.value=a.e.copy.value='Replace with a new test value'
 await a.do('change')
 assert.equal(a.sent[0].options.body,'A test only password\nReplace with a new test value')
 await a.do('logout')
 assert.equal(a.sent[1].options.body,'')
 assert.equal(a.dest(),'/access')
}
console.log('PANEL_PAGE_EN_IT_OK')
