// The beach is a tropical west shore at 21 degrees north on the
// observer's local time meridian. The device supplies a clock, no GPS.
// NOAA Global Monitoring Division, General Solar Position Calculations
// https://gml.noaa.gov/grad/solcalc/solareqns.PDF
const rad = Math.PI / 180;
const north = 300 * rad;
const sinLat = Math.sin(21 * rad), cosLat = Math.cos(21 * rad);
const day = 86400000;

export interface SunDirection { sunElev: number; sunAzim: number }

export function position(out: SunDirection, date: Date, minutes: number): void {
  const year=date.getFullYear(), jan=Date.UTC(year,0,1);
  const days=(Date.UTC(year+1,0,1)-jan)/day;
  const ordinal=(Date.UTC(year,date.getMonth(),date.getDate())-jan)/day;
  const g=2*Math.PI*(ordinal+(minutes-720)/1440)/days;
  const c=Math.cos(g),s=Math.sin(g),c2=Math.cos(2*g),s2=Math.sin(2*g);
  const correction=229.18*(.000075+.001868*c-.032077*s-.014615*c2-.040849*s2);
  const decl=.006918-.399912*c+.070257*s-.006758*c2+.000907*s2
            -.002697*Math.cos(3*g)+.00148*Math.sin(3*g);
  const hour=(minutes+correction-720)*rad/4;
  const equator=Math.cos(decl), meridian=equator*Math.cos(hour);
  const east=-equator*Math.sin(hour);
  const pole=cosLat*Math.sin(decl)-sinLat*meridian;
  const up=sinLat*Math.sin(decl)+cosLat*meridian;
  out.sunElev=Math.atan2(up,Math.hypot(east,pole));
  out.sunAzim=north-Math.atan2(east,pole);
}

export class ShoreSun {
  private readonly date=new Date();
  private sampled=-Infinity;
  live=true;
  minute=0;

  read(out:SunDirection, now:number, resting:boolean):void {
    // A running plate observes fractional seconds. A parked surface
    // needs the next clock tick, never its own presentation callback.
    if(!this.live || (resting && Math.floor(now/1000)===Math.floor(this.sampled/1000)))return;
    this.sampled=now;
    this.date.setTime(now);
    this.minute=this.date.getHours()*60+this.date.getMinutes()+
      (this.date.getSeconds()+this.date.getMilliseconds()/1000)/60;
    position(out,this.date,this.minute);
  }

  set(out:SunDirection, value:number|null, now:number):void {
    if(value===null){
      this.live=true;
      this.read(out,now,false);
    }else if(Number.isFinite(value)){
      if(this.live)this.date.setTime(now);
      this.live=false;
      this.minute=((value%1440)+1440)%1440;
      position(out,this.date,this.minute);
    }
  }
}
