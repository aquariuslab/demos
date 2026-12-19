/* The optical plate has two layouts for the very same density field.
 * Read them in place. Column coordinates address nodes, as in filmDepth.
 * No second, coarser reconstruction to cast a different shadow. */
static inline float sample_slice(const unsigned char *a,float u,float v){
    return between(between(a[0],a[1],u),between(a[row_width],a[row_width+1],u),v);
}
static inline float sheet_rho(V3 p){
    const float *l=plate.lens;
    float s=512*l[40];
    float x=(p.x-l[36])*s,y=(p.y-l[37])*s,z=(p.z-l[38])*s;
    if(!(x>=0&&x<512&&y>=0&&y<512&&z>=0&&z<512))return 0;
    int i=(int)x,j=(int)y,k=(int)z,off;
    if(compact){
        int a=i-crop_x,b=j-crop_y,c=k-crop_z;
        if(a<0||b<0||c<0||a>=row_width-1||b>=row_height-1||c>=depth_used-1)return 0;
        off=a+row_width*b+slice*c;
    }else{
        int slot=(int)pages[(i>>3)+64*((j>>3)+64*(k>>3))]-1;
        if(slot<0)return 0;
        off=9*((slot&15)+SHEET_ROW*((slot>>4)&15)+SHEET_PLANE*(slot>>8));
        off+=(i&7)+SHEET_ROW*(j&7)+SHEET_PLANE*(k&7);
    }
    const unsigned char *a=atlas+off;
    return between(sample_slice(a,x-i,y-j),sample_slice(a+slice,x-i,y-j),z-k);
}
static inline int layer_at(V3 p){
    return p.y<=film.peak&&layer_depth(p.x,p.z)>ss_fmax(.00018f,p.y);
}
static inline int water_at(V3 p){
    return layer_at(p)||(plate.lens[39]&&sheet_rho(p)>255*plate.lens[43]);
}
static V3 incident_normal(V3 p,V3 d){
    V3 n;
    if(layer_at(p)){
        float e=film.cell;
        n=v3(layer_depth(p.x-e,p.z)-layer_depth(p.x+e,p.z),2*e,
             layer_depth(p.x,p.z-e)-layer_depth(p.x,p.z+e));
    }else{
        float e=.82f*plate.lens[59];
        V3 a=v3(e,0,0),b=v3(0,e,0),c=v3(0,0,e);
        n=v3(sheet_rho(v3_sub(p,a))-sheet_rho(v3_add(p,a)),
             sheet_rho(v3_sub(p,b))-sheet_rho(v3_add(p,b)),
             sheet_rho(v3_sub(p,c))-sheet_rho(v3_add(p,c)));
    }
    return v3_norm(v3_dot(n,d)>0?v3_mul(n,-1):n);
}
// From a known dry and a known wet endpoint, find the wet side. Both
// phases together form a single water body where sheet and pool meet.
static inline V3 boundary_wet(V3 dry,V3 wet){
    for(int j=0;j<6;j++){
        V3 mid=v3_mul(v3_add(dry,wet),.5f);
        if(water_at(mid))wet=mid;else dry=mid;
    }
    return wet;
}
enum { BEAMS=64 };
// The photon and volume passes have finished. Borrow their common area.
// The two independent incident coordinates are a product of 64 columns
// and 64 rows. All 4096 beams share the signed height and time.
enum { STRIDE=2*BEAMS+2, FOOT=BEAMS*BEAMS,
       PHASES=(SS_OPT_VOL_CELLS-FOOT)/STRIDE };
_Static_assert(PHASES>0,"beam phase");
#define incident_support (g_stage.vol.tmp)
#define phase_at(i) (incident_support+FOOT+(i)*STRIDE)

// Orthographic footprint of each density kernel on the receiver. Every
// point of its trilinear support is inside this box enlarged by one cell.
// The margin also covers roundoff in the incremental light-ray walk.
// A zero crest can only discard tests against the airborne component.
static void mark_incident_support(float pitch,V3 light){
    __builtin_memset(incident_support,0,FOOT*sizeof(float));
    float sx=-light.x/light.y,sz=-light.z/light.y,scale=1/pitch;
    float halo=1.02f*plate.lens[59]+.001f;
    for(int i=0;i<(int)plate.lens[73];i++){
        Kernel *k=kernels+i;
        float x=k->c.x+sx*k->c.y-g_scene.caust_min_x;
        float z=k->c.z+sz*k->c.y-g_scene.caust_min_z;
        float a=k->r.x+halo+ss_abs(sx)*(k->r.y+halo);
        float b=k->r.z+halo+ss_abs(sz)*(k->r.y+halo);
        int x0=hi(0,ss_ifloor((x-a)*scale-.5f)),x1=lo(BEAMS-1,ss_ifloor((x+a)*scale+.5f));
        int z0=hi(0,ss_ifloor((z-b)*scale-.5f)),z1=lo(BEAMS-1,ss_ifloor((z+b)*scale+.5f));
        if(x1<x0)continue;
        float high=ss_fmax(halo,k->c.y+k->r.y+halo);
        for(int j=z0;j<=z1;j++)for(int n=x0;n<=x1;n++){
            float *u=incident_support+BEAMS*j+n;
            *u=ss_fmax(*u,high);
        }
    }
}
static void project_discharge(void){
    float *l=plate.lens;
    l[74]=l[75]=0;
    if(!g_scene.vol_parcels||(!l[39]&&!film.peak))return;
    const int samples=BEAMS;
    const SsVessel *v=&g_scene.ves;
    float scale=g_scene.caust_scale,ds=(SS_OPT_CAUSTIC_N-1.f)/samples;
    float spacing=ds/scale,area=ds*ds;
    V3 light=g_scene.key_dir;
    float ior=g_scene.n_liq,cell=l[39]?l[59]:film.cell;
    float top=film.peak,dt=.84f*cell;
    if(l[39])top=ss_fmax(top,l[37]+l[61]*512*cell);
    if(film.peak)dt=ss_fmin(dt,.84f*film.cell);
    float start=(top+dt)/-light.y;
    V3 delta=v3_mul(light,dt);
    mark_incident_support(spacing,light);
    // One binary32 descent. Every update rounds exactly as in a single
    // ray. The first sample at or below the film or its kernel is still
    // taken by water_at. If the table ends first, resume the original walk.
    V3 lift=v3_mul(light,start);
    float *first=phase_at(0);
    first[0]=0.f-lift.y;first[1]=dt;
    for(int i=0;i<samples;i++){
        float offset=(i+.5f)*spacing;
        first[2+i]=(g_scene.caust_min_x+offset)-lift.x;
        first[2+BEAMS+i]=(g_scene.caust_min_z+offset)-lift.z;
    }
    int last=0;
    while(last+1<PHASES){
        float *p=phase_at(last);
        if(p[1]>=start||p[0]+delta.y<=film.peak)break;
        ++last;
        float *out=phase_at(last);
        out[0]=p[0]+delta.y;out[1]=p[1]+dt;
        for(int i=2;i<2+BEAMS;i++){
            out[i]=p[i]+delta.x;
            out[BEAMS+i]=p[BEAMS+i]+delta.z;
        }
    }
    for(int j=0;j<samples;j++)for(int i=0;i<samples;i++){
        float x=g_scene.caust_min_x+(i+.5f)*spacing,z=g_scene.caust_min_z+(j+.5f)*spacing;
        float volume=incident_support[j*samples+i];
        if(!volume&&!film.peak)continue;
        V3 target=v3(x,0,z);
        // The separate glass walk already deposits these photons.
        if(v->on){
            float h=(v->by1+.05f)/-light.y;
            V3 origin=v3_sub(target,v3_mul(light,h));
            SsVHit hit;
            if(ss_vessel_hit(v,ss_to_local_pt(origin),ss_to_local_dir(light),0,SS_M_ALL,&hit)&&hit.t<h)continue;
        }
        int a=0,b=last+1;
        if(volume<=film.peak)a=last;
        else while(b-a>1){
            int mid=(a+b)/2;
            if(phase_at(mid)[0]>volume)a=mid;
            else b=mid;
        }
        const float *at=phase_at(a);
        V3 from=v3(at[2+i],at[0],at[2+BEAMS+j]),p=from;
        float t=at[1];
        for(;t<start;t+=dt){
            p=v3_add(from,delta);
            if(water_at(p))break;
            from=p;
        }
        if(!water_at(p)){
            if(!water_at(target))continue;
            p=target;
        }
        p=boundary_wet(from,p);
        ss_splat_world(3,x,z,ds,area);
        l[74]+=1;
        V3 n=incident_normal(p,light);
        float weight=area*(1-ss_fresnel_dielectric(-v3_dot(n,light),ior));
        V3 q=v3_refract(light,n,1/ior);
        if(q.y>=-.001f)continue;
        float length=-p.y/q.y;
        V3 spot=v3_add(p,v3_mul(q,length)),wet=p;
        for(float s=dt;s<length;s+=dt){
            V3 b=v3_add(p,v3_mul(q,s));
            if(water_at(b)){wet=b;continue;}
            V3 edge=boundary_wet(b,wet);
            length=v3_dot(q,v3_sub(edge,p));
            V3 m=incident_normal(edge,q);
            weight*=1-ss_fresnel_dielectric(-v3_dot(q,m),1/ior);
            V3 out=v3_refract(q,m,ior);
            if(out.y>=-.001f){weight=0;break;}
            spot=v3_add(edge,v3_mul(out,-edge.y/out.y));
            break;
        }
        if(weight<=0)continue;
        l[75]+=weight/area;
        ss_splat_world(0,spot.x,spot.z,ds,weight*ss_exp_minus(g_scene.sig_a.x*length));
        ss_splat_world(1,spot.x,spot.z,ds,weight*ss_exp_minus(g_scene.sig_a.y*length));
        ss_splat_world(2,spot.x,spot.z,ds,weight*ss_exp_minus(g_scene.sig_a.z*length));
    }
}

#undef incident_support
#undef phase_at
