/* The camera follows the potential of this orbit. Use fractional raster
 * displacements throughout, even when a pixel is smaller than 1e-200.
 * No pixel reads, global attractor or additional reference image. */
static EvalResult aim_pixel(double x,double y){
    double *u=g_uniforms, m=u[U_PSCALE_MANT];
    int exp=(int)u[U_PSCALE_EXP],limit=(int)u[U_MAX_ITER];
    double s=ss_ldexp(m,exp);
    double a=u[U_CENTER_RE]+x*s, b=u[U_CENTER_IM]+y*s;
    int ref=u[U_USE_PERTURB]!=0.;
    int fexp=(u[U_LOG10_ZOOM]>115. || exp<-380 || g_total_ref_len>BROT_REF_MAX_LEN)?1:0;
    switch((int)u[U_FAMILY]){
    case BROT_FAM_JULIA:
        return eval_julia(a,b,u[U_JULIA_RE],u[U_JULIA_IM],m,exp,limit,x,y,ref,fexp);
    case BROT_FAM_TRICORN: return ref?power_orbit(x,y,m,exp,2,limit,fexp):eval_tricorn(a,b,s,limit);
    case BROT_FAM_MULTIBROT: return ref?power_orbit(x,y,m,exp,(int)u[U_POWER],limit,fexp):eval_multibrot(a,b,s,(int)u[U_POWER],limit);
    case BROT_FAM_BURNING_SHIP: return ref
        ?eval_burning_ship_perturb(x,y,m,exp,limit,fexp):eval_burning_ship_double(a,b,s,limit);
    case BROT_FAM_NEWTON:{
        EvalResult e={0};
        const int nova=(int)u[U_NOVA_FLAG];
        BasinSample q=basin_orbit(x,y,a,b,(int)u[U_POWER]==5?5:3,nova,limit);
        e.escaped=q.resolved;
        e.nx=q.ax;e.ny=q.ay;
        e.d_px=q.resolved?q.d_px:1.e9;
        if(nova)e.d_px=q.reach>0.?.45/q.reach:1.e9;
        return e;
    }
    default: return ref?eval_mandelbrot_perturb(x,y,m,exp,limit,fexp)
                       :eval_mandelbrot_double(a,b,s,limit);
    }
}
static const double axes[32][2]={{1,0},{-1,0},{0,1},{0,-1},
    {.707107,.707107},{-.707107,.707107},{.707107,-.707107},{-.707107,-.707107},
    {.923879533,.382683432},{-.923879533,.382683432},{.923879533,-.382683432},{-.923879533,-.382683432},
    {.382683432,.923879533},{-.382683432,.923879533},{.382683432,-.923879533},{-.382683432,-.923879533},
    {0.9807852804,0.19509032202},
    {0.8314696123,0.55557023302},
    {0.55557023302,0.8314696123},
    {0.19509032202,0.9807852804},
    {-0.19509032202,0.9807852804},
    {-0.55557023302,0.8314696123},
    {-0.8314696123,0.55557023302},
    {-0.9807852804,0.19509032202},
    {-0.9807852804,-0.19509032202},
    {-0.8314696123,-0.55557023302},
    {-0.55557023302,-0.8314696123},
    {-0.19509032202,-0.9807852804},
    {0.19509032202,-0.9807852804},
    {0.55557023302,-0.8314696123},
    {0.8314696123,-0.55557023302},
    {0.9807852804,-0.19509032202}};
/* The boundary here separates basins, not bounded and escaping orbits.
 * Compare adjacent limits during bisection, so a continuous translation
 * of a nova root is never mistaken for a boundary. */
static int basin_edge(EvalResult a,EvalResult b){
    if((int)g_uniforms[U_FAMILY]!=BROT_FAM_NEWTON)return a.escaped!=b.escaped;
    double x=a.nx-b.nx,y=a.ny-b.ny;
    return a.escaped!=b.escaped || (a.escaped && x*x+y*y>.0625);
}
static int aim_basin(double x,double y,double w,double h,EvalResult e){
    double near=1.e30;
    int horns=(int)g_uniforms[U_FAMILY]!=BROT_FAM_NEWTON;
    // Start a second, interleaved search only when all of the first
    // rings missed the local structure. Stop on a subpixel crossing.
    for(int pass=0;pass<(horns?2:1) && near==1.e30;pass++)
    for(double r=pass?.707106781:.5;r<2*(w+h) && r*r<near*4.;r*=2.){
        for(int j=0;j<(horns?32:8);j++){
            double u=x+r*axes[j][0],v=y+r*axes[j][1];
            if(u<=-w||u>=w||v<=-h||v>=h)continue;
            EvalResult a=e,b=aim_pixel(u,v);
            if(!basin_edge(a,b))continue;
            double l=x,t=y;
            for(int k=0;k<27;k++){
                double m=.5*(u+l),n=.5*(v+t);
                EvalResult c=aim_pixel(m,n);
                if(basin_edge(a,c)){u=m;v=n;b=c;}else{l=m;t=n;a=c;}
            }
            double dx=u-x,dy=v-y,d=dx*dx+dy*dy;
            if(horns){
                // Smooth components can produce a false edge at the
                // iteration ceiling. Prefer a resolved filament nearby.
                EvalResult outside=a.escaped?a:b;
                if(outside.iter+32>=(int)g_uniforms[U_MAX_ITER])continue;
                // A pair that separates quickly at the same scale is
                // more stable under the following change of precision.
                double sensitivity=outside.iter*1./g_uniforms[U_MAX_ITER];
                d+=r*r*sensitivity*sensitivity;
            }
            if(basin_edge(a,b) && d<near){
                near=d;g_probe_out[5]=u;g_probe_out[6]=v;g_probe_out[7]=0.;
                if(dx*dx+dy*dy<.0001)return 1;
            }
        }
        if(!horns && near<1.e30)return 1;
    }
    return near<1.e30;
}
// The same attracting cycle can be reached through two completely
// different paths. Seek the local maximum in the critical orbit's
// spherical derivative. A slow convergence alone is no target.
static int aim_nova(double x,double y,double w,double h,EvalResult origin){
    double bx=x,by=y,best=origin.d_px,scale=.5;
    // Evaluate successive rings from the fingertip. Retain the closest
    // ring that resolves a narrow feature. All offsets are in this view.
    for(double r=.5;r<2*(w+h) && best>.04;r*=1.625){
        double last=best;
        for(int j=0;j<16;j++){
            double u=x+r*axes[j][0],v=y+r*axes[j][1];
            if(u<=-w||u>=w||v<=-h||v>=h)continue;
            double d=aim_pixel(u,v).d_px;
            if(d<best){bx=u;by=v;best=d;scale=r;}
        }
        if(best<r*.14 && (best<last || best<1.))break;
    }
    // Refine below one display address before admitting the next
    // magnification. Never round the target to the closest pixel.
    for(double r=scale*.5;r>.0001 && best>.0001;r*=.5){
        double px=bx,py=by;
        for(int j=0;j<8;j++){
            double u=px+r*axes[j][0],v=py+r*axes[j][1];
            if(u<=-w||u>=w||v<=-h||v>=h)continue;
            double d=aim_pixel(u,v).d_px;
            if(d<best){bx=u;by=v;best=d;}
        }
    }
    if(best>1.)return 0;
    g_probe_out[5]=bx;g_probe_out[6]=by;g_probe_out[7]=best;
    return 1;
}
BROT_EXPORT int br_aim(double x,double y) {
    int f=(int)g_uniforms[U_FAMILY];
    if(f==BROT_FAM_NEBULABROT || f==BROT_FAM_BUDDHABROT)return 0;
    double w=g_uniforms[U_WIDTH]*.5,h=g_uniforms[U_HEIGHT]*.5;
    double px=x,py=y;
    EvalResult e=aim_pixel(px,py);
    if(f==BROT_FAM_NEWTON)return g_uniforms[U_NOVA_FLAG]?aim_nova(x,y,w,h,e):aim_basin(x,y,w,h,e);
    if((f==BROT_FAM_TRICORN || (f==BROT_FAM_MULTIBROT && g_uniforms[U_LOG10_ZOOM]>1.75))
        && aim_basin(x,y,w,h,e))return 1;
    if(!e.escaped){
        /* Inside a component the gradient vanishes. Bracket an outside
         * orbit on a growing ring, then bisect that local crossing. */
        double near=1.e30;
        for(double r=.5;r<2*(w+h) && !e.escaped;r*=2){
            for(int k=0;k<8;k++){
                double a=x+r*axes[k][0],b=y+r*axes[k][1];
                if(a<=-w||a>=w||b<=-h||b>=h)continue;
                EvalResult c=aim_pixel(a,b);
                if(c.escaped && c.d_px<near){e=c;near=c.d_px;px=a;py=b;}
            }
        }
        if(!e.escaped)return 0;
        double ax=x,ay=y;
        for(int k=0;k<22;k++){
            double a=(px+ax)*.5,b=(py+ay)*.5;
            EvalResult c=aim_pixel(a,b);
            if(c.escaped){px=a;py=b;e=c;}else{ax=a;ay=b;}
        }
    }
    /* z / dz supplies the outward normal. Only accept a step which
     * reduces the distance to the set. Rejected trials leave no motion. */
    double step=.82;
    for(int i=0;i<38 && e.d_px>1.e-5;i++){
        double a=px-step*e.nx*e.d_px,b=py-step*e.ny*e.d_px;
        if(a<=-w||a>=w||b<=-h||b>=h){step*=.5;continue;}
        EvalResult next=aim_pixel(a,b);
        if(next.escaped && next.d_px<e.d_px){
            px=a;py=b;e=next;step=.82;
        }else{
            step*=.5;
            if(step<1.e-6)break;
        }
    }
    g_probe_out[5]=px;g_probe_out[6]=py;g_probe_out[7]=e.d_px;
    return e.d_px<1.;
}
