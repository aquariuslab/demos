// Check the solver against the point function used by the optical ray.
// Use the actual contact pitch and positions on both sides of the grid.
static double ss_sample_drop(const SsDropBed &p,int i,int j,int side){
    double sum=0.;
    for(int z=0;z<side;z++)for(int x=0;x<side;x++){
        float dx=float((i+(x+.5)/side)*double(BR_LAT_DX)+(double(p.ox)-p.x));
        float dz=float((j+(z+.5)/side)*double(BR_LAT_DX)+(double(p.oz)-p.z));
        sum+=ss_drop(dx,dz,p.r,p.x,p.z);
    }
    return sum/(side*side);
}
static bool ss_check_deposits(){
    double worst=0.,coarse=0.,residual=0.;
    int checked=0;
    for(int k=0;k<4;k++){
        BrLatP p={};
        p.x0=-25.6f;p.z0=-12.8f;
        BrFootprint f={};
        f.x=-1.231f+.811f*k;f.z=.404f-.355f*k;
        f.radius=k==3?.51f:.354f-.062f*k;
        SsDropBed s={};
        s.prepare(&p,&f);
        if(s.local!=(k<3))return false;
        double volume=0.;
        int n=0;
        for(int j=s.z0;j<s.z1;j++)for(int i=s.x0;i<s.x1;i++){
            const float v=s.at(i,j);
            if(v!=s.integrate(i,j))return false;
            volume+=v;
            if((++n%11)!=3||v==0.f)continue;
            double exact=ss_sample_drop(s,i,j,768);
            double error=fabs(exact-v),old=fabs(exact-ss_sample_drop(s,i,j,6));
            if(error>worst)worst=error;
            if(old>coarse)coarse=old;
            checked++;
        }
        if(fabs(volume)>residual)residual=fabs(volume);
    }
    fprintf(stderr,"sand cells %d, peak difference from dense point samples %.8g, six by six %.8g, volume residual %.8g\n",checked,worst,coarse,residual);
    return checked>40 && worst<2.e-6 && worst*100.<coarse && residual<1.e-6;
}
