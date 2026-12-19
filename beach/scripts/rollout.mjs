// Publish the immutable files before offering a document which needs them.
// Both sides of the switch serve the same asset names and bytes. The first
// stage leaves a working old page in place if verification fails.
import { strict as assert } from 'node:assert'
import { execFileSync } from 'node:child_process'
import { cp, lstat, mkdtemp, readFile, readdir, rm, writeFile } from 'node:fs/promises'
import { join, resolve } from 'node:path'
import { tmpdir } from 'node:os'
import { setTimeout as wait } from 'node:timers/promises'

const dry=process.argv.includes('--dry-run')
const verify=process.argv.includes('--verify-only')
const sources=process.argv.slice(2).filter(x=>!['--dry-run','--verify-only'].includes(x)).map(p=>resolve(p))
assert.ok(verify||sources.length===1||sources.length===2,'pass the current live dist and optionally its predecessor')
const prior=sources[0], next=resolve('dist')
assert.ok(sources.every(p=>p!==next),'keep the previous dist separate from the new build')
const name=JSON.parse(await readFile('package.json','utf8')).name.replace(/^aquarius-/,'')
assert.ok(['beach','brot'].includes(name))
const host=name+'.aquariuslab.org'
const origin='https://'+host+'/'
const config=await readFile('wrangler.toml','utf8')
assert.ok(config.includes('name = "aquariuslab-'+name+'"') && config.includes('pattern = "'+host+'"'))
const scratch=await mkdtemp(join(tmpdir(),name+'-rollout-'))
const bridge=join(scratch,'bridge')
const cli=process.env.WRANGLER || 'wrangler'
function deploy(dir,label){
  const args=['deploy','--assets',dir,'--message',label,'--old-asset-ttl','86400']
  if(dry)args.push('--dry-run')
  execFileSync(cli,args,{stdio:'inherit'})
}
async function previewKey(dir){
  const html=await readFile(join(dir,'index.html'),'utf8')
  const value=html.match(/property="og:image" content="([^"]+)"/)?.[1]
  assert.ok(value?.startsWith(origin+'og/'+name+'-'))
  const key=value.slice(origin.length)
  assert.match(key,/^og\/(beach|brot)-[0-9a-f]{12}\.png$/)
  return key
}
async function matches(dir,key){
  const raw=await readFile(join(dir,key||'index.html'))
  const response=await fetch(origin+key,{cache:'no-store',redirect:'error',signal:AbortSignal.timeout(60000)})
  return response.ok && raw.equals(Buffer.from(await response.arrayBuffer()))
}
async function ready(dir,keys){
  const deadline=Date.now()+300000
  let since=0
  while(Date.now()<deadline){
    const checks=await Promise.all(keys.map(k=>matches(dir,k).catch(()=>false)))
    if(checks.every(Boolean)){
      since ||= Date.now()
      if(Date.now()-since>=60000)return
    }else{
      since=0
      console.log('Waiting for',keys.filter((_,i)=>!checks[i]))
    }
    await wait(5000)
  }
  throw Error('The public page and its dependencies did not settle. Check the active stage before retrying.')
}
try {
  if(!dry && !verify)assert.ok(process.argv.slice(2).every(s=>!s.startsWith('--')),'unknown option')
  if(verify){
    const keys=['',...(await readdir(join(next,'assets'))).map(name=>'assets/'+name),await previewKey(next)]
    await ready(next,keys)
    console.log('One minute of matching public reads across',keys.length,'paths.')
  } else {
    await Promise.all([prior,next].map(async dir=>{
      for(const item of await readdir(dir,{recursive:true})){
        const stat=await lstat(join(dir,item))
        assert.ok(stat.isFile()||stat.isDirectory(),'unexpected path in distribution')
      }
      for(const file of ['index.html','_headers','space/softspace_'+name+'.wasm'])assert.ok((await lstat(join(dir,file))).isFile())
    }))
    execFileSync(process.execPath,['scripts/retain-assets.mjs',...sources],{stdio:'inherit'})
    execFileSync(process.execPath,['tests/entry.mjs'],{stdio:'inherit'})
    await cp(prior,bridge,{recursive:true})
    const keys=['']
    const incoming=(await readdir(join(next,'assets'))).map(name=>{
      assert.match(name,/^[\w.-]+-[\w-]+\.(?:js|css|wasm|tide|key\.gz)$/)
      return 'assets/'+name
    })
    incoming.push(await previewKey(next))
    for(const k of incoming){
      const bytes=await readFile(join(next,k))
      try{await writeFile(join(bridge,k),bytes,{flag:'wx'})}
      catch(e){if(e.code!=='EEXIST')throw e}
      assert.ok(bytes.equals(await readFile(join(bridge,k))),'immutable asset collision at '+k)
      keys.push(k)
    }
    assert.ok((await readFile(join(bridge,'index.html'))).equals(await readFile(join(prior,'index.html'))))
    if(!dry)assert.ok(await matches(prior,''),'the supplied page is no longer live')
    deploy(bridge,name+' · make the incoming assets available')
    if(!dry)await ready(bridge,keys)
    deploy(next,name+' · switch the page')
    if(!dry)await ready(next,keys)
    console.log(dry?'Both deployment plans built. No changes published.':'Both stages verified.')
  }
}finally{
  await rm(scratch,{recursive:true,force:true})
}
