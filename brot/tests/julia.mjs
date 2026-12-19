// Run against a built preview like tests/flight.mjs. Compare the original
// ordered laws independently and read all 68 words after every landing.
import {webkit, chromium} from 'playwright-core'
import {strict as assert} from 'node:assert'
const browser=process.env.CHROMIUM ? await chromium.launch({executablePath:process.env.CHROMIUM}) : await webkit.launch()
try {
  const page=await browser.newPage({viewport:{width:390,height:844},deviceScaleFactor:3,isMobile:true,hasTouch:true})
  const errors=[]
  page.on('pageerror',e=>errors.push(e.message))
  await page.goto(process.env.AQ_URL || 'http://127.0.0.1:4183/')
  await page.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().brotStage===2)
  const result=await page.evaluate(()=>{
    const a=window.__aquariusBrot
    a.setPaused(true)
    a.stepExact(-a.ringLen)
    const first=a.curState.slice(), arrival=a.simStep
    a.setFamily('julia')
    const base=a.simStep, seed=a.curState.slice()
    const must=(expr,msg)=>{if(!expr)throw Error(msg+' at '+a.simStep)}
    const match=(v,w,label)=>{
      const i=v.findIndex((x,k)=>x!==w[k])
      must(i===-1,label+' word '+i+' '+v[i]+' != '+w[i])
    }
    let checks=0
    const verify=(expected,label)=>{
      const packed=new Uint32Array(68)
      a.packCurrentState(packed)
      match(packed,a.curState,label+' pack')
      match(a.curState,expected,label)
      checks++
    }
    const seek=t=>a.stepExact(t-a.simStep)
    const initial=a.retainedHistoryBytes
    const n=32768
    a.stepExact(n)
    const travel=a.retainedHistoryBytes-initial
    must(travel===76,'explicit storage '+travel)
    const ticket=a.pinFuture()
    const words=seed.slice(), values=new Float64Array(words.buffer)
    const literal=[seed]
    for(let i=1;i<=n;i++) {
      words[66]++
      words[67]++
      const theta=words[66]*.015
      values[32]=(values[32]+.025)%(2*Math.PI)
      values[28]=-.74543+.055*Math.cos(theta)
      values[29]=.11301+.055*Math.sin(theta*1.31)
      if(!(i%64))literal.push(words.slice())
    }
    for(let j=0;j<literal.length;j++){
      const i=(j*277)%literal.length
      seek(base+i*64); verify(literal[i],'sequential')
    }
    seek(base+8192);const middle=a.pinFuture()
    a.zoomAt(.47,.51,1.25)
    a.stepExact(77)
    const branch=a.curState.slice(), fork=a.pinFuture()
    for(const [key,expected] of [[ticket,words],[middle,literal[128]],[fork,branch],[ticket,words]]){
      must(a.openFuture(key),'open')
      verify(expected,'reopen')
    }
    seek(arrival-7);seek(arrival);verify(first,'arrival')
    seek(base+n);verify(words,'redo')
    // Admit exactly one real parent tick per call. The original oscillator,
    // lens, phase, transport and visit all remain in this browser's module.
    const c=a.computer, m=c.machine, old=c.due
    const lens=()=>{const q=m.ss_v12_read();return new Float64Array(m.memory.buffer,q,41).slice()}
    const live=[a.curState.slice()], before=a.retainedHistoryBytes
    try {
      c.due=()=>1
      a.setPaused(false)
      for(let j=1;j<=138;j++) {
        if(j===61){
          a.setPaused(true)
          for(let k=0;k<23;k++)a.advanceDue()
          a.setPaused(false)
        }
        a.advanceDue()
        const q=lens(), theta=(words[66]+j)*.006
        const expected=live[j-1].slice(), pair=new Float64Array(expected.buffer)
        expected[66]++;expected[67]++
        pair[28]=-.74543+.048*Math.cos(theta)+q[5]*.015
        pair[29]=.11301+.048*Math.sin(theta*1.27)+q[8]*.015
        verify(expected,'live')
        live.push(expected)
      }
    } finally { c.due=old; a.setPaused(true) }
    const total=a.retainedHistoryBytes-before
    must(total===168,'live storage '+total)
    const parent=lens(), tip=a.pinFuture()
    for(let j=137;j>=0;j--){a.stepExact(-1);verify(live[j],'inverse')}
    for(let j=1;j<139;j++){a.stepExact(1);verify(live[j],'forward')}
    seek(base+n+38)
    const gap=a.pinFuture()
    a.panBy(.11,-.04)
    a.stepExact(9)
    const other=a.curState.slice(), otherTicket=a.pinFuture()
    for(const [key,expected] of [[gap,live[38]],[otherTicket,other],[tip,live[138]]]){
      must(a.openFuture(key),'mixed open')
      verify(expected,'mixed')
    }
    seek(arrival-9);seek(base+n+61);verify(live[61],'crossing')
    seek(base+n+138);verify(live[138],'head')
    match(lens(),parent,'parent')
    const far=8000000000000037, cost=a.retainedHistoryBytes
    a.stepExact(far)
    const high=a.curState.slice(), highAt=a.simStep, wide=a.retainedHistoryBytes-cost
    must(wide===76 && highAt===base+n+138+far,'wide reach')
    must(high[66]===Number((BigInt(live[138][66])+BigInt(far))&0xffffffffn),'theta carry')
    a.stepExact(-far);verify(live[138],'wide return')
    a.stepExact(2**32+41);seek(highAt);verify(high,'wide split')
    a.stepExact(-1);a.stepExact(1);verify(high,'last inverse')
    return {checks,travel,total,wide,highAt}
  })
  assert.deepEqual(errors,[])
  console.log(JSON.stringify(result))
} finally { await browser.close() }
