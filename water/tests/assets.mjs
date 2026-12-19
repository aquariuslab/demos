// A cache which ignores query parameters must still see distinct programs.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
const html=readFileSync('dist/index.html','utf8')
// Test only the active entry. A previous tab can use a retained file.
const entry=html.match(/src="\.\/(assets\/index-[\w-]+\.js)"/)
A.ok(entry)
const js=readFileSync('dist/'+entry[1],'utf8')
for(const name of ['softspace_vessel12','softspace_optics']){
  const b=readFileSync('public/space/'+name+'.wasm')
  const key=createHash('sha256').update(b).digest('hex').slice(0,16)
  const route='assets/'+name+'-'+key+'.wasm'
  A.deepEqual(readFileSync('dist/'+route),b)
  A.ok(js.includes(route))
  A.ok(js.includes('sha256-'+createHash('sha256').update(b).digest('base64')))
  A.deepEqual(readFileSync('dist/space/'+name+'.wasm'),b)
  if(name==='softspace_vessel12'){
    const script=html.indexOf('id="vessel-program" data-src="./'+route+'"')
    A.ok(script>0 && script<html.indexOf('type="module"'))
    A.equal(html.split(route).length,2)
    A.ok(!html.includes('rel="preload" as="fetch"'))
  }
}
console.log('verified immutable module paths, source bytes and a single early request')
