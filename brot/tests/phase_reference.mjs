// Independent sequential projection of the same visit. Keep previous rounded phase on every update.
const shots=[1,251,252,253,4096,4096000,409600000,2048000000],out=[];
let k=0,phase=0;
for(const n of shots){
 while(k<n){phase=(phase+.025)%(2*Math.PI);k++}
 out.push({n,phase})
}
console.log(JSON.stringify(out));
