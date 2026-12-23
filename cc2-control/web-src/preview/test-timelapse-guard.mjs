// node >= 24, no browser connection. Only mocks of the HTTP endpoint and DOM.
import assert from 'node:assert/strict'
import { downloadVideo } from '../src/lib/timelapse.ts'

const box = (type, bytes, large = false) => {
  const b = Buffer.alloc((large ? 16 : 8) + bytes)
  b.writeUInt32BE(large ? 1 : b.length, 0)
  b.write(type,4)
  if (large) b.writeBigUInt64BE(BigInt(b.length),8)
  return b
}
const ftyp = box('ftyp', 16)
const movie = box('moov', 128)
const media = box('mdat', 512)
const valid = Buffer.concat([ftyp, movie, media])
const error = Buffer.from('{"error":"The printer time-lapse service did not answer"}\n')
assert.equal(error.length, 58)

let clicks = 0, requests = 0
globalThis.document = {
  body: { append() {} },
  createElement(tag) {
    assert.equal(tag,'a')
    return {
      click() {
        assert.match(this.href, /^blob:/)
        assert.equal(this.download,'A B+1.mp4')
        clicks++
      },
      remove() {}
    }
  }
}
globalThis.window = { setTimeout(cb) { cb() } }
const endpoint='/api/history/timelapse?task=local-1'
const cases = [
  ['reported-size-504',error,false,504,'application/json'],
  ['busy',error,false,409,'application/json'],
  ['service-error',error,false,502,'application/json'],
  ['json-200',error,false,200,'application/json'],
  ['wrong-body-as-mp4',error,false],
  ['html',Buffer.from('<!DOCTYPE html>'),false],
  ['empty',Buffer.alloc(0),false],
  ['only-media',Buffer.concat([ftyp,media]),false],
  ['empty-media',Buffer.concat([ftyp,movie,box('mdat',0)]),false],
  ['incomplete-tail',valid.subarray(0,-1),false],
  ['short-header',valid.subarray(0,6),false],
  ['declared-size',valid,false,200,'video/mp4',valid.length+16],
  ['partial-http',valid,false,206],
  ['ordinary',valid,true],
  ['large-box',Buffer.concat([ftyp,box('mdat',510,true),movie]),true],
  ['chunked',valid,true,200,'video/mp4',null],
]
for (const [label,body,ok,status=200,mime='video/mp4',length=body.length] of cases) {
  globalThis.fetch=async (url,options)=>{
    requests++
    assert.equal(url,endpoint)
    assert.equal(options.redirect,'error')
    const headers={'Content-Type':mime}
    if (length !== null) headers['Content-Length']=String(length)
    return new Response(body,{status,headers})
  }
  const prev=clicks
  assert.equal(await downloadVideo(endpoint,'A B+1.gcode'),ok,label)
  assert.equal(clicks-prev,Number(ok),label)
}
assert.equal(requests,cases.length)
console.log(JSON.stringify({scenarios: cases.length,accepted: clicks,rejected: requests-clicks,one_request_per_case:true,synthetic:true}))
