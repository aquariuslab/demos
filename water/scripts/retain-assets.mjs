// Run after the build, with the last one or two verified dist directories.
// Keep previous immutable paths available to an already issued document.
// A previous index.html, worker, or unversioned file must never replace a
// route in the current build.
import { readFile, writeFile, lstat } from 'node:fs/promises'
import { join } from 'node:path'
import { createHash } from 'node:crypto'
import { strict as assert } from 'node:assert'

const prior=process.argv.slice(2)
assert.ok(prior.length>0 && prior.length<=2,'pass one or two previous dist directories')
const files=new Map()
for(const dir of prior) {
  const html=await readFile(join(dir,'index.html'),'utf8')
  // Follow references from this generation only. Its own carry-over
  // assets expire when they no longer appear in a retained document.
  const refs=new Set(Array.from(html.matchAll(/(?:href|src|data-src)="\.?\/assets\/([\w.-]+)"/g), m=>m[1]))
  assert.equal([...refs].filter(s=>/^index-[\w-]+\.js$/.test(s)).length,1)
  assert.ok([...refs].some(s=>s.startsWith('softspace_vessel12-')))
  for(const name of refs) {
    assert.match(name,/^(?:index-[\w-]+\.(?:css|js)|softspace_(?:vessel12|optics)-[0-9a-f]{16}\.wasm)$/)
    const path=join(dir,'assets',name)
    assert.ok((await lstat(path)).isFile())
    const bytes=await readFile(path)
    if(name.endsWith('.js')) {
      for(const [,wasm] of bytes.toString().matchAll(/assets\/(softspace_(?:vessel12|optics)-[0-9a-f]{16}\.wasm)/g))refs.add(wasm)
    }
    if(name.endsWith('.wasm')){
      const key=createHash('sha256').update(bytes).digest('hex').slice(0,16)
      assert.ok(name.endsWith('-'+key+'.wasm'))
    }
    if(files.has(name))assert.ok(files.get(name).equals(bytes),name)
    files.set(name,bytes)
  }
}
for(const [name,bytes] of files){
  const target=join('dist','assets',name)
  try {
    await writeFile(target,bytes,{flag:'wx'})
    console.log('retained',name)
  } catch (e) {
    if(e.code!=='EEXIST')throw e
    assert.ok((await lstat(target)).isFile() && (await readFile(target)).equals(bytes),name)
  }
}
