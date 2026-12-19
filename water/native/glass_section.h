/* Integrate the actual tapered base and hollow wall. Three-point Gauss
 * quadrature is exact here: even the transverse second moment has degree
 * four in height. The rounded lip is idealised as a flat termination. */
typedef struct { float base_volume, wall_volume, centre, inertia; } GlassSection;
static GlassSection section(float rb,float rr,float h,float base,float wall){
    double area[2]={0,0},first=0,second=0;
    for(int j=0;j<2;j++){
        double y0=j?base:0,y1=j?h:base,d=(y1-y0)*.5;
        for(int k=-1;k<=1;k++){
            double y=y0+d*(1+k*.774596669241483377);
            double ro=rb+(rr-rb)*y/h,ri=j ? ro-wall : 0;
            double dm=d*(k?5.:8.)/9.*3.141592653589793*(ro*ro-ri*ri);
            area[j]+=dm;
            first+=y*dm;
            second+=(y*y+(ro*ro+ri*ri)*.25)*dm;
        }
    }
    double m=area[0]+area[1],arm=first/m;
    return (GlassSection){area[0],area[1],arm,second/m-arm*arm};
}
BODY_API float ss_glass_centre(float rb,float rr,float h,float base,float wall){
    return section(rb,rr,h,base,wall).centre;
}
