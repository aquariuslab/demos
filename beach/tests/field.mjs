// Compare the sampler embedded in the native shader with an independent
// interpolation on the input floats. Include the outer half-texels and
// the one-cell sentinel that stands in for an unoccupied field.
import {readFileSync} from 'node:fs'
import {strict as assert} from 'node:assert'
import {webkit,chromium} from 'playwright-core'
const source=readFileSync('native/plate.frag','utf8')
const volume=source.includes('float volumeNoise(')
const prefix=source.slice(0,source.indexOf('#endif',source.indexOf('#ifdef FIELD_FETCH'))+6)
  .replace(/layout\(location=\d+\)\s*out[^;]+;/g,'').replace('out vec4 pixel;','').replace(/uniform vec4 (?:u|extra)\[\d+\];/g,'')
const b=process.env.CHROMIUM?await chromium.launch({executablePath:process.env.CHROMIUM}):await webkit.launch()
try{
 const page=await b.newPage()
 const result=await page.evaluate(({prefix,volume})=>{
  const gl=document.createElement('canvas').getContext('webgl2')
  const hw=!!gl.getExtension('OES_texture_float_linear')
  const results=[]
  for(const dims of (volume?[[1,1],[257,17],[512,256],[64,64,64]]:[[1,1],[257,17],[128,128]])){
   const [x,y,z=1]=dims,d=dims.length,target=d===3?gl.TEXTURE_3D:gl.TEXTURE_2D
   let seed=17
   function random(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296}
   const data=Float32Array.from({length:x*y*z},()=>2*random()-1)
   const n=32768,uv=Float32Array.from({length:n*d},(_,i)=>{
    const k=dims[i%d],j=Math.floor(i/d)
    if(j<10)return [-1,0,.5/k,1/k,1.5/k,.5,1-.5/k,1,2,1-.125/k][j]
    return 1.1*random()-.05
   })
   const tex=gl.createTexture()
   gl.bindTexture(target,tex)
   for(const axis of [gl.TEXTURE_WRAP_S,gl.TEXTURE_WRAP_T,gl.TEXTURE_WRAP_R])gl.texParameteri(target,axis,gl.CLAMP_TO_EDGE)
   if(d===2)gl.texImage2D(target,0,gl.R32F,x,y,0,gl.RED,gl.FLOAT,data)
   else gl.texImage3D(target,0,gl.R32F,x,y,z,0,gl.RED,gl.FLOAT,data)
   const coords=gl.createBuffer()
   gl.bindBuffer(gl.ARRAY_BUFFER,coords)
   gl.bufferData(gl.ARRAY_BUFFER,uv,gl.STATIC_DRAW)
   gl.enableVertexAttribArray(0)
   gl.vertexAttribPointer(0,d,gl.FLOAT,false,0,0)
   const buffer=gl.createBuffer()
   gl.bindBuffer(gl.TRANSFORM_FEEDBACK_BUFFER,buffer)
   gl.bufferData(gl.TRANSFORM_FEEDBACK_BUFFER,16*n,gl.STREAM_READ)
   gl.bindBufferBase(gl.TRANSFORM_FEEDBACK_BUFFER,0,buffer)
   const maxErr=[]
   for(const manual of (hw?[true,false]:[true])){
    const p=gl.createProgram()
    function attach(type,text){
     const s=gl.createShader(type)
     gl.shaderSource(s,text);gl.compileShader(s)
     if(!gl.getShaderParameter(s,gl.COMPILE_STATUS))throw Error(gl.getShaderInfoLog(s))
     gl.attachShader(p,s);gl.deleteShader(s)
    }
    const head=manual?prefix.replace('#version 300 es','#version 300 es\n#define FIELD_FETCH 1'):prefix
    // Transform feedback also returns the texel coordinates. A driver
    // may fuse the multiply and half-texel shift on a non-power-of-two grid.
    const pos=d===3?'coords*vec3(textureSize(plane1,0))-.5':'vec3(coords*vec2(textureSize(plane0,0))-.5,0.)'
    const call=d===3?'volumeNoise(coords)':'field2(plane0,coords).x'
    attach(gl.VERTEX_SHADER,head+'\nlayout(location=0) in vec'+d+' coords; out vec4 value; void main(){value=vec4('+call+','+pos+');gl_Position=vec4(0.,0.,0.,1.);}')
    attach(gl.FRAGMENT_SHADER,'#version 300 es\nprecision highp float;out vec4 pixel;void main(){pixel=vec4(0.);}')
    gl.transformFeedbackVaryings(p,['value'],gl.INTERLEAVED_ATTRIBS)
    gl.linkProgram(p)
    if(!gl.getProgramParameter(p,gl.LINK_STATUS))throw Error(gl.getProgramInfoLog(p))
    gl.useProgram(p)
    for(const filter of [gl.TEXTURE_MIN_FILTER,gl.TEXTURE_MAG_FILTER])gl.texParameteri(target,filter,manual?gl.NEAREST:gl.LINEAR)
    gl.enable(gl.RASTERIZER_DISCARD)
    gl.beginTransformFeedback(gl.POINTS);gl.drawArrays(gl.POINTS,0,n);gl.endTransformFeedback()
    const dest=new Float32Array(4*n)
    gl.getBufferSubData(gl.TRANSFORM_FEEDBACK_BUFFER,0,dest)
    if(gl.getError())throw Error('transform feedback')
    let worst=0,coordinateError=0
    for(let j=0;j<n;j++){
     let sum=0
     const pos=dims.map((k,i)=>dest[j*4+i+1])
     for(let i=0;i<d;i++)coordinateError=Math.max(coordinateError,Math.abs(pos[i]-(uv[j*d+i]*dims[i]-.5)))
     for(let mask=0;mask<(1<<d);mask++){
      let weight=1,offset=0,stride=1
      for(let i=0;i<d;i++){
       const whole=Math.floor(pos[i]),frac=pos[i]-whole,hi=(mask>>i)&1
       weight*=hi?frac:1-frac
       offset+=stride*Math.min(dims[i]-1,Math.max(0,whole+hi))
       stride*=dims[i]
      }
      sum+=data[offset]*weight
     }
     worst=Math.max(worst,Math.abs(sum-dest[4*j]))
    }
    maxErr.push(worst,coordinateError)
    gl.deleteProgram(p)
   }
   results.push({dims,n,shader:maxErr[0],position:maxErr[1],hardware:maxErr[2]})
   gl.deleteBuffer(buffer);gl.deleteBuffer(coords);gl.deleteTexture(tex)
  }
  return results
 },{prefix,volume})
 console.log(JSON.stringify(result))
 for(const row of result){
   assert.ok(row.shader<5e-7)
   assert.ok(row.position<=Math.max(...row.dims)*2**-23)
 }
} finally {await b.close()}
