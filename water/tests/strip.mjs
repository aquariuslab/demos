import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'

const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const instance=()=>new WebAssembly.Instance(mod).exports
const load=async file=>import('data:text/javascript;base64,'+Buffer.from(transpile(
  readFileSync('src/engine/'+file+'.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const {FluidKernel}=await load('fluidKernel')
const {SCALE_TIERS}=await load('hilbertProbe')
function world(tier){
  const f=new FluidKernel(),m=instance()
  m.ss_v12_init()
  f.setVolumeScale(SCALE_TIERS[tier].volumeScale,tier)
  f.initContainedWater('tumbler')
  f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  return {m,f}
}
// Independent explicit expansion on a small ring, with clipping to each
// sheet prefix, odd origins, velocity edits, overlap rejection and wrap.
const N=488281250000000n
const seam=2n*(N/2n*11n/12n), L=1n<<44n
const rec=m=>[...new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12)]
const go=(f,t)=>f.stepExact(t-f.simStep)
function mark(m,l,s,p,e,dx){return m.ss_mark_flip(l,s+(e<<20),p,dx&255)}
{
 const a=instance(),b=instance()
 for(const m of [a,b]){m.ss_rod_scale(3);m.ss_sheet_edit(3,7,100n,31)}
 for(const [p,s] of [[100n,7],[101n,-12]]){
  A.ok(mark(a,7,3,p,5,s))
  for(let j=0;j<32;j++)A.ok(mark(b,7,3,p-2n*BigInt(j),0,j%2?-s:s))
 }
 A.equal(mark(a,7,3,96n,2,1),0)
 A.equal(mark(a,7,4,20n,40,1),0)
 for(const n of [46n,82n,104n,144n]){
  for(let k=0n;k<n;k++){
   const from=(k*29n)%(n/2n),to=from+((k+1n)*13n%(n/2n-from+1n))
   for(const end of [3,4,5]){
    const query=m=>m.ss_sheet_excess(7,n,k,from,to,end)
    A.equal(query(a),query(b))
   }
   for(let i=k&1n;i<n;i+=2n)
    A.equal(a.ss_sheet_hit(3,7,n,k,i),b.ss_sheet_hit(3,7,n,k,i))
  }
 }
 for(const k of [0n,1n,2n,20n,51n,N/2n-12n,N/2n-1n,N/2n,11n*N/24n]){
  for(const m of [a,b])m.ss_wsim_begin(k)
  A.deepEqual(rec(a),rec(b));A.equal(a.ss_rod_channel(7),b.ss_rod_channel(7))
 }
 console.log('direct expansion equal, two parities, truncated ranges, seam and actuator')
}
function sign(w,i){return w>>BigInt(i)&1n?1:-1}
function strips(m,w){
 for(let i=0;i<50;i++)for(let b=0;b<2;b++)
  A.ok(mark(m,577,950+i+b*50,seam-2n*BigInt(168+i),44,(b?-1:1)*sign(w,i)))
 A.equal(m.ss_mark_count(),100)
}
const P=N/2n,period=r=>(r%P+P)%P
function expected(w,r,S){
 const h=period(seam/2n-168n+r),c=Number(((h+1n)*12n-1n)/P)
 const k=h-P*BigInt(c)/12n,delta=Array(12).fill(0n)
 let T=0
 for(let i=0;i<50;i++){
  const j=k-BigInt(i)
  if(S>950+i&&S<=1000+i&&j>=0n&&j<L&&!(j&1n))T+=sign(w,i)
 }
 delta[c]=-2n*BigInt(T);delta[(c+11)%12]=2n*BigInt(T)
 return {delta,excess:(c%2?4:-4)*T}
}
for(const w of [0x2d13788ad39c5n,0x0c7e419895464n]){
 const m=instance(),b=instance()
 strips(m,w)
 const levels=[1,1000,1000000]
 const times=Array.from({length:97},(_,i)=>168n+BigInt(i))
 for(let c=0n;c<12n;c++)for(const rank of [-1n,0n,1n,47n,48n,49n,L-1n,L,L+48n,L+49n])
   times.push(period(168n+rank+(P*c/12n-seam/2n)))
 const observations=[]
 for(const S of levels){
  const tier=levels.indexOf(S)+1
  m.ss_rod_scale(tier);b.ss_rod_scale(tier)
  for(const r of times){
   for(const x of [m,b])x.ss_wsim_begin(r)
   const {delta,excess}=expected(w,r,S),base=rec(b)
   A.deepEqual(rec(m).map((n,i)=>n-base[i]),delta)
   const actual=m.ss_rod_channel(577)-b.ss_rod_channel(577)
   A.equal(actual,excess||0)
   if(S===1000&&observations.length<96)observations.push(actual)
  }
 }
 let read=0n
 for(let k=0;k<50;k++){
   const bit=(observations[k]-(observations[k-2]||0))/4
   A.equal(Math.abs(bit),1);if(bit>0)read|=1n<<BigInt(k)
 }
 A.equal(read,w);A.equal(observations[50],4)
 console.log('recovered',read.toString(16),'bytes',m.ss_mark_count()*16,'step 51',observations[50], 'checks',times.length*3)
}
{
 const {f,m}=world(3)
 f.stepExact(40)
 const original=f.stateDigest()
 const w=0x2d13788ad39c5n
 const addr=(s,p)=>577n*10n**24n/8192n+BigInt(s)*N+(p+2n*BigInt(f.rodStep))%N
 for(let i=0;i<50;i++)for(let b=0;b<2;b++){
   A.ok(f.setStrip(addr(950+i+b*50,seam-2n*BigInt(168+i)),44,sign(w,i)*(b?-1:1)))
 }
 const edited=f.stateDigest(),start=f.simStep
 f.stepExact(128)
 A.equal(f.rodStep,168)
 const past=f.stateDigest(),at=f.simStep
 for(const [s,p,hits,zero] of [[967,429998959788532n,[1028,1018],[1029,1019]],[999,412406773744068n,[1011,917],[1010,916]]]){
  const probe=()=>[336n,337n].map(k=>m.ss_sheet_hit(s,577,N,k,p+k))
  A.deepEqual(probe(),hits)
  A.ok(f.setContact(addr(s,p),0));A.deepEqual(probe(),zero)
  A.equal(f.contactBytes,1616)
  f.stepExact(-1);A.deepEqual(probe(),hits);A.equal(f.stateDigest(),past)
 }
 f.setVolumeScale(SCALE_TIERS[2].volumeScale,2)
 f.stepExact(96)
 const end=f.simStep,answer=f.stateDigest()
 go(f,-12);A.equal(f.contactBytes,0)
 go(f,start-100);A.equal(f.stateDigest(),original)
 go(f,start);A.equal(f.stateDigest(),edited)
 go(f,at);A.equal(f.stateDigest(),past)
 go(f,end);A.equal(f.stateDigest(),answer)
 console.log('zero overrides, undo, scale and full cold return',end,answer)
}

// On the same bowl fork, compare the exact runs to 96 time-limited
// coefficients. They agree for all 128 common steps and all 96 later
// steps. At the next step the finite construction has lost its tail.
{
 function visit(){
  const {m,f}=world(3)
  f.stepExact(1)
  const prep=(form,t)=>{f.setContainer('tumbler');f.setContainer(form);f.triggerPourImpulse(1.36);f.stepExact(t)}
  prep('tumbler',48);prep('goblet',48);prep('bowl',40)
  console.log('fork',f.simStep,f.rodStep,f.stateDigest())
  return {m,f}
 }
 const Q=10n**24n/8192n
 const w=0x2d13788ad39c5n
 const {m:a,f:u}=visit(),{m:b,f:v}=visit(),{m:c,f:flat}=visit()
 A.equal(u.rodStep,40)
 const base=u.stateDigest()
 const sign=i=>i>=50?0:(w>>BigInt(i)&1n)?1:-1
 const address=(i,j)=>577n*Q+BigInt(i)*N+seam-2n*BigInt(j+128)
 let z=0,sum=0
 for(let j=0;j<97;j++){
  z=j===96?-sum:sign(j)-z;sum+=z
  A.ok(flat.setContact(address(950,j),z));A.ok(flat.setContact(address(1000,j),-z))
  if(j<50){
   A.ok(u.setStrip(address(950+j,j),44,sign(j)))
   A.ok(u.setStrip(address(1000+j,j),44,-sign(j)))
  }
 }
 // Give each independent sheet its actual finite prefix. End a row
 // after an even number of packets so its signed total remains zero.
 // The flat control has the same channel sums but different moments.
 for(let i=0;i<50;i++){
  let j=i
  for(let k=6;k>0;k--)if((96-i+(i&1))&(1<<k)){
   A.ok(v.setStrip(address(950+i,j),k,sign(i)))
   A.ok(v.setStrip(address(1000+i,j),k,-sign(i)))
   j+=1<<k
  }
  A.equal(j,96+(i&1))
 }
 const all=[u,v,flat],at=Math.max(...all.map(f=>f.simStep))
 for(const f of all)while(f.simStep<at)A.ok(f.setContact(0n,0))
 const bytes=f=>Buffer.from(f.previous.buffer,f.previous.byteOffset,f.previous.byteLength)
 let split=0
 const compare=()=>{
  for(const f of all)f.stepExact(1)
  A.ok(bytes(u).equals(bytes(v)),'packed fluid differs at '+u.simStep)
  if(!split&&!bytes(u).equals(bytes(flat)))split=u.rodStep
  for(let i=0;i<2048;i++){
   A.equal(a.ss_rod_channel_exact(i),b.ss_rod_channel_exact(i))
   A.equal(a.ss_rod_channel_exact(i),c.ss_rod_channel_exact(i))
  }
  for(let i=577;i<8192;i+=2048)A.equal(a.ss_rod_lever_exact(i),b.ss_rod_lever_exact(i))
 }
 for(let i=0;i<128;i++)compare()
 A.equal(split,0)
 const mark=u.stateDigest(),t=u.simStep
 console.log('common prefix',u.simStep,v.simStep,u.contactBytes,v.contactBytes,mark)
 for(const f of all)f.setVolumeScale(SCALE_TIERS[2].volumeScale,2)
 for(let i=0;i<96;i++)compare()
 A.ok(split>168&&split<=264)
 console.log('equal totals with distinct sheet support split at',split)
 console.log('96 steps equal',u.stateDigest(),v.stateDigest())
 const end=u.stateDigest(),k=u.simStep
 const go=t=>u.stepExact(t-u.simStep)
 go(-12);A.equal(u.contactBytes,0);go(143);A.equal(u.stateDigest(),base)
 go(t);A.equal(u.stateDigest(),mark);go(k);A.equal(u.stateDigest(),end)
 for(const f of all)f.stepExact(1)
 A.equal(c.ss_rod_channel(577),762)
 A.equal(a.ss_rod_channel(577),766)
 A.equal(b.ss_rod_channel(577),762)
 console.log('full strip continues at step 97')
}

// Same observer now, different next response. Two packets and 2^44
// alternate within the same sector. The edited head is common to both.
// Their first unmatched crossing is rank 2, 2051 complete ticks away.
{
 const a=world(3),b=world(3),P=10n**24n-4098n,tail=P-2n*(L-1n)
 for(const [v,power] of [[a,1],[b,44]]){
   const {f}=v,old=f.materialContact(tail).center2
   A.ok(f.setStrip(P,power,37));A.ok(f.setContact(P,-19))
   A.equal(f.contactBytes,32)
   A.equal(f.materialContact(tail).center2-old,power===1?0n:-74n)
   const h=f.stateDigest()
   f.stepExact(-2);A.equal(f.contactBytes,0);A.equal(f.materialContact(tail).center2,old)
   f.stepExact(2);A.equal(f.stateDigest(),h)
 }
 function compare(t,delta){
   for(const {m} of [a,b])m.ss_wsim_begin(t)
   const differences=rec(b.m).map((x,i)=>x-rec(a.m)[i])
   const desired=Array(12).fill(0n)
   if(delta){desired[0]=-74n;desired[11]=74n}
   A.deepEqual(differences,desired)
   A.equal(b.m.ss_rod_channel(2047)-a.m.ss_rod_channel(2047),delta?-148:0)
 }
 for(let t=0n;t<2051n;t++)compare(t,false)
 compare(2051n,true);compare(2052n,false)
 const last=2049n+L-1n
 compare(last-1n,true);compare(last,false)
 compare(2051n,true);compare(0n,false)
 console.log('32 bytes each, checked every tick from 0 through 2052, first force difference at 2051, last packet crosses at',String(last))
}
