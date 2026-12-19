/* Measure only the free part of the liquid. Samples are barycentric
 * combinations of the eight corners fetched by a ray. Counting cells,
 * not texture entries, makes the measure invariant to overlapping pages.
 * For fixed x and z the trilinear field is linear in y. Each vertical
 * interval contributes a uniform density distribution up to its endpoints.
 * Accumulate those intervals by their differences in fixed point. This
 * keeps the answer independent of storage order. */
enum { Q=8, LEVELS=256*Q, UNIT=1<<24 };
static int64_t edges[LEVELS+1];
static int inverse_span[LEVELS];
static inline void span(int a,int b){
    int l=lo(a,b),r=hi(a,b);
    int w=hi(1,r-l);
    int rate=inverse_span[w];
    edges[l]+=rate;edges[l+w]-=rate;
}
// Restrict the integral to the part above the pool. Its share of the
// fill was already deposited on the table by table_layer(). The measured
// volume is the union of the two shapes, including where a stream lands.
static inline void exposed(int a,int b,float clipped){
    if(clipped<=0){span(a,b);return;}
    if(clipped>=1)return;
    int left=a+(int)((b-a)*clipped+(b<a?-.5f:.5f));
    int l=lo(left,b),w=hi(1,hi(left,b)-l);
    int rate=(int)(UNIT*(1-clipped)/w+.5f);
    edges[l]+=rate;edges[l+w]-=rate;
}
typedef struct {float a,b,c,d;} Bed;
static inline Bed sample_bed(float x,float z,float dx){
    float l=dx*(7.f/32),r=dx*(25.f/32);
    return (Bed){layer_depth(x+l,z+l),layer_depth(x+r,z+l),
                 layer_depth(x+l,z+r),layer_depth(x+r,z+r)};
}
static inline void add_levels(const Bed *bed,float y,float inv,int a,int b,int c,int d,int e,int f,int g,int h){
    // Two Gauss points in each horizontal direction, rounded to 7/32.
    // Lower and upper horizontal faces are bilinear interpolants.
    int ab=a*25+b*7,ba=a*7+b*25,cd=c*25+d*7,dc=c*7+d*25;
    int ef=e*25+f*7,fe=e*7+f*25,gh=g*25+h*7,hg=g*7+h*25;
    if(!bed){
        span((ab*25+ef*7+64)>>7,(cd*25+gh*7+64)>>7);
        span((ba*25+fe*7+64)>>7,(dc*25+hg*7+64)>>7);
        span((ab*7+ef*25+64)>>7,(cd*7+gh*25+64)>>7);
        span((ba*7+fe*25+64)>>7,(dc*7+hg*25+64)>>7);
    }else{
        exposed((ab*25+ef*7+64)>>7,(cd*25+gh*7+64)>>7,(bed->a-y)*inv);
        exposed((ba*25+fe*7+64)>>7,(dc*25+hg*7+64)>>7,(bed->b-y)*inv);
        exposed((ab*7+ef*25+64)>>7,(cd*7+gh*25+64)>>7,(bed->c-y)*inv);
        exposed((ba*7+fe*25+64)>>7,(dc*7+hg*25+64)>>7,(bed->d-y)*inv);
    }
}
static Bed cached_bed[512];
static int cached_z[512];
static void scan_block(int start,int w,int h,int d,V3 origin,float dx,int x0,int y0,int z0){
    float inv=1/dx;
    __builtin_memset(cached_z,0,w*sizeof *cached_z);
    for(int z=0;z<d;z++)for(int y=0;y<h;y++){
        float height=origin.y+(y+y0)*dx;
        if(height<=-dx)continue;
        const unsigned char *a=atlas+start+slice*z+row_width*y,*b=a+row_width;
        const unsigned char *c=a+slice,*e=b+slice;
        // The spare bytes in the atlas permit an unaligned 16-byte read
        // including the far node of the last row. No writes cross a tile.
        for(int i=0;i<w;i+=8){
            v128_t ends=wasm_v128_or(wasm_v128_or(wasm_v128_load(a+i),wasm_v128_load(b+i)),
                                    wasm_v128_or(wasm_v128_load(c+i),wasm_v128_load(e+i)));
            unsigned nonzero=wasm_i8x16_bitmask(wasm_i8x16_ne(ends,wasm_i8x16_splat(0)));
            unsigned cells=(nonzero|(nonzero>>1)) & (i+8<=w?255u:(1u<<(w-i))-1);
            for(;cells;cells&=cells-1){
                int k=i+__builtin_ctz(cells);
                const Bed *bed=0;
                if(height<film.peak){
                    if(cached_z[k]!=z+1){
                        cached_z[k]=z+1;
                        cached_bed[k]=sample_bed(origin.x+(x0+k)*dx,origin.z+(z0+z)*dx,dx);
                    }
                    bed=cached_bed+k;
                }
                add_levels(bed,height,inv,a[k],a[k+1],b[k],b[k+1],c[k],c[k+1],e[k],e[k+1]);
            }
        }
    }
}
static float liquid_level(double markers,float pitch,float dx,V3 origin){
    if(!inverse_span[1])for(int i=1;i<LEVELS;i++)inverse_span[i]=(UNIT+i/2)/i;
    __builtin_memset(edges,0,sizeof edges);
    if(compact)scan_block(0,row_width-1,row_height-1,depth_used-1,origin,dx,crop_x,crop_y,crop_z);
    else for(int i=0;i<tiles;i++){
        int first=9*((i&15)+SHEET_ROW*((i>>4)&15)+SHEET_PLANE*(i>>8));
        int page=sheet_page[i];
        scan_block(first,8,8,8,origin,dx,(page&63)*8,((page>>6)&63)*8,(page>>12)*8);
    }
    double ratio=pitch/dx,remaining=4.*UNIT*markers*ratio*ratio*ratio;
    int64_t density=0;
    for(int j=LEVELS-1;j>=0;--j){
        density-=edges[j+1];
        if(density>0 && remaining<=density){
            float index=j+1.f-(float)(remaining/density);
            // Keep at least half a stored quantum between water and zero
            // so the empty guard and a quantised trace remain distinct.
            return ss_fmin(254.5f,ss_fmax(index/Q,.5f))/255;
        }
        remaining-=density;
    }
    return .5f/255;
}
