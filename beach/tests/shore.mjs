import fs from 'node:fs'
import {gunzipSync} from 'node:zlib'
import {strict as assert} from 'node:assert'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(fs.readFileSync('public/space/softspace_beach.wasm'))
const arrival=gunzipSync(fs.readFileSync('public/space/arrival.tide'))
const keyHash=createHash('sha256').update(fs.readFileSync('public/space/arrival.tide')).digest('hex')
assert.ok(fs.readFileSync('src/engine/beachPool.ts','utf8').includes(keyHash),'arrival checksum in the loader')
const n=512*256,Q=4194304
function trial(planes=false){
  const m=new WebAssembly.Instance(mod).exports
  if(planes)m.ss_beach_planes()
  m.ss_beach_default_world()
  m.ss_beach_set_seed(7,0)
  const set=(step,print)=>{
    m.ss_beach_set_world_scalars(step/120,1.05,.42,.12,4.8,0,0,2.35,print?4:3,2,step)
    m.ss_beach_set_footprint(0,-2.6,-3.2,.32,.14)
    m.ss_beach_set_footprint(1,-1.9,-2.5,.32,.14)
    m.ss_beach_set_footprint(2,-1.2,-1.9,.34,.13)
    if(print)m.ss_beach_set_footprint(3,print[0],print[1],print[2]??.32,print[3]??.14)
    m.ss_beach_set_ripple(0,1.5,3.8,1.8,.14)
    m.ss_beach_set_ripple(1,4.2,7.5,2.4,.11)
  }
  set(630)
  const open=()=>{
    set(630)
    new Uint8Array(m.memory.buffer,m.ss_arrival_ptr(),arrival.length).set(arrival)
    assert.equal(m.ss_arrival_open(),1)
  }
  open()
  const grid=name=>new Int32Array(m.memory.buffer,m['ss_beach_lat_'+name+'_ptr'](),n)
  const hash=()=>['w','b','fx','fz'].reduce((h,k)=>h.update(grid(k)),createHash('sha256')).digest('hex')
  const keep=()=>new Float32Array(m.memory.buffer,m.ss_beach_fp_keep_ptr(),16)[3]
  return {m,open,grid,hash,keep,seek(step,print){set(step,print);m.ss_beach_lat_update()}}
}
const a=trial(),b=trial()
const {m}=a
const x0=m.ss_beach_lat_x0(),z0=m.ss_beach_lat_z0()
const x=2,cx=Math.floor((x-x0)*10),col=j=>j*512+cx
const z=-3.55,cz=Math.floor((z-z0)*10),i=col(cz),foot=[x,z]
const total=v=>v.reduce((s,w)=>s+w,0)
const field=a.grid('b').slice(), origin=a.hash()
const results=[]
let moved, maxFlux=0
b.seek(630,foot)
assert.deepEqual(b.grid('w'),a.grid('w'))
const depth=b.grid('b').map((v,k)=>v-field[k])
assert.equal(total(depth),0)
const cut=depth.reduce((s,d)=>s+Math.max(0,-d),0)
assert.ok(cut>0)
for(const tick of [631,650,680,710,740,770,800,860]){
  a.seek(tick); b.seek(tick,foot)
  const f=a.grid('fz'),g=b.grid('fz')
  const w=a.grid('w'),v=b.grid('w')
  const oldWater=w[i], newWater=v[i]
  let flux=0,held=0
  for(let j=-4;j<=4;j++)for(let k=-4;k<=4;k++){
    const p=i+j*512+k
    held+=v[p]-w[p];flux+=Math.abs(f[p]-g[p])
  }
  maxFlux=Math.max(flux,maxFlux)
  moved??=flux?tick:undefined
  assert.equal(total(b.grid('b')),total(field))
  results.push([tick,oldWater/Q,newWater/Q,flux,held*10/Q,b.keep()])
}
const end=b.hash()
console.log('x,z',foot,'cut litres',cut*10/Q,'first flux',moved,'peak',maxFlux,'tick, depth metres before/after, flux L1, excess litres, retention',results)
assert.equal(moved,631)
assert.ok(maxFlux>0 && b.keep()<1 && results.some(r=>r[4]>0))
b.open();assert.equal(origin,b.hash())
b.seek(630,foot);b.seek(860,foot);assert.equal(b.hash(),end)
b.open();b.seek(630,[x+.22,z]);b.seek(860,[x+.22,z]);assert.notEqual(b.hash(),end)
console.log('replay and new branch',end,b.hash())

// Below arrival there is no dissipative wash. Use the same balanced
// bed on each side of a kick, then return its changed water to step 630.
{
 const clean=trial(),pressed=trial()
 const wet=[2,0]
 clean.seek(599);pressed.seek(599)
 const earlier=clean.hash()
 clean.seek(600);pressed.seek(600);pressed.seek(600,wet)
 const imprint=pressed.hash()
 const change=pressed.grid('b').map((v,k)=>v-clean.grid('b')[k])
 assert.equal(total(change),0)
 assert.equal(change.reduce((s,v)=>s+Math.max(0,v),0),544095)
 for(const k of ['w','fx','fz'])assert.deepEqual(pressed.grid(k),clean.grid(k))
 clean.seek(601);pressed.seek(601,wet)
 const flow=pressed.hash()
 assert.ok(['fx','fz'].some(k=>pressed.grid(k).some((v,i)=>v!==clean.grid(k)[i])))
 pressed.seek(620,wet);pressed.seek(600,wet)
 assert.equal(pressed.hash(),imprint)
 pressed.seek(599);assert.equal(pressed.hash(),earlier)
 pressed.seek(600);pressed.seek(601,wet);assert.equal(pressed.hash(),flow)
 clean.seek(630);pressed.seek(630,wet)
 assert.ok(pressed.grid('w').some((v,i)=>v!==clean.grid('w')[i]))
 const changed=pressed.hash()
 pressed.seek(700,wet);pressed.seek(630,wet)
 assert.equal(pressed.hash(),changed)
 console.log('signed bed, velocity, water and return',earlier,imprint,flow,changed)
}

// The exchange with the sea still supplies rec[2] at a same-time
// press. Updating the bed cannot rewrite that completed interval.
{
 const p=trial()
 const capture=()=>new Uint32Array(p.m.memory.buffer,p.m.ss_beach_rec_ptr(),8*n).slice()
 const differences=(a,b,channel)=>{
   let changed=0
   for(let i=channel;i<a.length;i+=8)if(a[i]!==b[i])changed++
   return changed
 }
 p.seek(637)
 const before=capture(), start=p.hash()
 p.seek(637,[2.05,-2.65,.10,0])
 const dry=capture()
 assert.equal(p.hash(),start)
 const errors=Array.from({length:8},(_,i)=>differences(before,dry,i))
 console.log('zero-depth press, changed cells per component',errors)
 assert.deepEqual(errors,Array(8).fill(0))
 p.seek(637,[2.05,-2.65,.10,.14])
 const pressed=capture()
 assert.notEqual(p.hash(),start)
 assert.equal(differences(before,pressed,2),0)
 assert.ok(differences(before,pressed,0)>0)
 console.log('real relief preserved all previous depth rates',n)
}
{
 const p=trial(), records=new Map()
 for(const t of [630,637,660,680,690,719,690,660,637,630]){
  p.seek(t)
  const current=new Uint32Array(p.m.memory.buffer,p.m.ss_beach_rec_ptr(),8*n).slice()
  if(records.has(t)){
    const old=records.get(t)
    const errors=Array(8).fill(0)
    for(let i=0;i<current.length;i++)if(current[i]!==old[i])errors[i%8]++
    console.log('checkpoint',t,errors.join(','))
    assert.deepEqual(errors,Array(8).fill(0))
  } else records.set(t,current)
 }
}

// A fresh arrival must report the signed interval somebody can visit.
// Compare against independent water differences, including dry cells.
{
 const p=trial()
 const rec=()=>new Float32Array(p.m.memory.buffer,p.m.ss_beach_rec_ptr(),8*n).slice()
 p.seek(630)
 const initial=rec(), w=p.grid('w').slice()
 p.seek(629)
 const previous=p.grid('w')
 let moving=0
 for(let i=0;i<n;i++){
   assert.equal(initial[8*i+2],Math.fround((w[i]-previous[i])*120/Q))
   if(w[i]!==previous[i])moving++
 }
 assert.ok(moving>0)
 p.seek(630)
 assert.deepEqual(rec(),initial)
 console.log('arrival matched water change across all cells, moving',moving)
}

// Independently read the old record stream and the three planes through
// the same signed visit. Check all bits, including the two channels that
// the optical surface never uploads. The pick uses the full native view.
{
 const raw=trial(),planes=trial(true),p=planes.m,q=raw.m
 const record=m=>new Uint32Array(m.memory.buffer,m.ss_beach_rec_ptr(),8*n)
 const point=m=>{
  m.ss_beach_pick(-.61,.13,1170,2532)
  return new Uint32Array(m.memory.buffer,m.ss_beach_pick_out_ptr(),4).slice()
 }
 let words=0
 for(const t of [630,629,630,637,657,709,637,630]){
  const mark=t>=637?[2.05,-2.65,.32,.14]:undefined
  raw.seek(t,mark);planes.seek(t,mark)
  assert.equal(planes.hash(),raw.hash())
  const a=record(q),b=record(p)
  for(let i=0;i<n;i++){
   const j=8*i,k=4*i,l=4*n+2*i,m=6*n+2*i
   assert.equal(a[j],b[k]);assert.equal(a[j+1],b[k+1])
   assert.equal(a[j+2],b[m]);assert.equal(a[j+3],b[l]);assert.equal(a[j+4],b[l+1])
   assert.equal(a[j+5],b[k+2]);assert.equal(a[j+6],b[k+3]);assert.equal(a[j+7],b[m+1])
  }
  words+=8*n
  assert.deepEqual(point(q),point(p))
  p.ss_plate_changed()
  const command=new Uint32Array(p.memory.buffer,p.ss_plate_prepare()+512,37)
  assert.equal(command[1],p.ss_beach_rec_ptr())
  assert.equal(command[13],p.ss_beach_rec_ptr()+16*n)
  assert.equal(command[6],1)
  p.ss_plate_prepare()
  assert.equal(command[6],2)
 }
 console.log('Direct wave projection, exact pick and',words,'matched words')
}

// Independently enumerate rays and their sampling stencil. Check the
// native transfer against every requested word, including a paused turn,
// the outermost clamped flow samples and loss of the presentation context.
{
 const scene=trial(true),p=scene.m
 const full=p.memory.buffer
 const valid=[new Uint8Array(n),new Uint8Array(n)]
 const seen=[0,0]
 let samples=0
 function check(w,h,yaw,pitch,camY,changed,fresh){
  p.ss_beach_set_world_scalars(5.25,1.05,.42,.12,4.8,yaw,pitch,camY,3,2,630)
  p.ss_beach_prepare_frame(w,h)
  if(changed)p.ss_plate_changed()
  const off=p.ss_plate_prepare(),lens=new Float32Array(full,off,128)
  const cmd=new Uint32Array(full,off+512,25)
  for(const i of [0,1]){
   if(changed||fresh)valid[i].fill(0)
   const parts=p.ss_plate_select(i*2,+fresh)
   assert.ok(parts>=0&&parts<=10)
   const channels=i===0?4:2
   const source=new Uint32Array(full,cmd[1+12*i],n*channels)
   for(let k=0;k<parts;k++){
    const [at,x,y,nx,ny]=new Uint32Array(full,p.ss_plate_part(k),5)
    assert.ok(nx>0&&ny>0&&x+nx<=512&&y+ny<=256)
    const data=new Uint32Array(full,at,nx*ny*channels)
    for(let j=0;j<ny;j++){
     const start=512*(j+y)+x
     const row=data.subarray(j*nx*channels,(j+1)*nx*channels)
     assert.deepEqual(row,source.subarray(start*channels,(start+nx)*channels))
     valid[i].fill(1,start,start+nx)
    }
    seen[i]+=nx*ny
   }
  }
  const u=lens
  for(let j=0;j<=10;j++)for(let i=0;i<=12;i++){
   const a=(2*i/12-1)*w/h,b=2*j/10-1
   const ray=k=>u[4+k]+.72*(a*u[8+k]+b*u[12+k])
   const scale=Math.hypot(ray(0),ray(1),ray(2))
   for(const t of [0,.1,1,2,4,8,12,16,25,31,42,82,2100]){
    const x=(u[0]-u[20]+t*ray(0)/scale)*10,z=(u[2]-u[21]+t*ray(2)/scale)*10
    for(let dz=-2;dz<=2;dz++)for(let dx=-2;dx<=2;dx++){
     const col=Math.max(0,Math.min(511,Math.floor(x)+dx))
     const row=Math.max(0,Math.min(255,Math.floor(z)+dz))
     assert.ok(valid[1][512*row+col]&&valid[0][512*row+col])
     samples++
    }
   }
  }
 }
 check(430,932,.36,-.145,1.68,true,true)
 assert.ok(seen[0]<n&&seen[1]<n)
 const before=seen.slice()
 check(430,932,.36,-.145,1.68,false,false)
 assert.deepEqual(seen,before)
 for(let k=0;k<36;k++){
   check(k%2?932:430,k%2?430:932,Math.PI*k/18,[.55,-.82,-.1][k%3],k%5?2.35:.5,k%3===0,k%7===0)
 }
 console.log('complete physical columns, sampled contacts',samples,'initial field sizes',before)
}
