// one signed mound and its local source ring. for s = (r/R)^2,
// the integral of (1-s)^3 (1-5s) over a disk is zero because its
// primitive is s (1-s)^4. the same holds for every daughter disk.
// all daughters lie inside the parent and wholly in one quadrant.
// address the only possible child at each scale, even on a boundary.
float ss_drop(float dx,float dz,float radius,float fx,float fz){
    uint key=uint(int(fx*2048.0f))*0x85ebca6bu ^ uint(int(fz*2048.0f))*0xc2b2ae35u
           ^ uint(int(radius*4096.0f))*0x9e3779b9u;
    float r=1.9f*radius;
    float x=dx/r, z=dz/r, h=0.0f, a=1.0f;
    while(a>0.0f){
        float s=x*x+z*z;
        if(s>=1.0f)break;
        float w=1.0f-s;
        h+=a*w*w*w*(1.0f-5.0f*s);
        // The farthest possible child centre has radius .393*sqrt(2).
        // Add the .285 child support. Its squared limit is below .709.
        // Each child gains at most .404. The remaining signed height
        // is below .68*a, so it cannot move h by half an ulp here.
        if(s>.709f || a<1.0e-36f || a<(h<0.0f?-h:h)*2.0e-8f)break;
        uint child=(x<0.0f?1u:0u)+(z<0.0f?2u:0u);
        key=(key^(key>>16u)^child)*0x7feb352du+0x9e3779b9u;
        x=((x<0.0f?-x:x)-(0.300f+float((key>>8u)&31u)*0.003f))/0.285f;
        z=((z<0.0f?-z:z)-(0.300f+float((key>>16u)&31u)*0.003f))/0.285f;
        a*=0.28f+float((key>>24u)&31u)*0.004f;
    }
    return h;
}
