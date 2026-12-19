/* The light, free water and film are zero outside their occupied rows.
 * The consumer still sees the same rectangular lattice and the original
 * texture filter. A missing region is a proof of zero in both this field
 * and the field last admitted to this particular texture. No previous
 * sample values or screen pixels are retained here.
 *
 * The issuer owns one optical command. Its pressure and photon scratch
 * is free after preparation. Pack one exposed box at a time in that same
 * space. The caller consumes a box before asking for the next one.
 *
 * The contained surface, the light map and the table film are also held
 * here as admitted to their texture. For those three a missing region is
 * a proof of equal bits, and only words that differ cross to the display.
 * The dense free-water volume keeps the proof of zero above. */
typedef struct {uint16_t x0,y0,z0,x1,y1,z1;} Support;
typedef struct {
    uint32_t ptr,x,y,z,w,h,d;
} FieldBox;
enum { MAX_BOXES=8 };

static FieldBox field_box;
_Static_assert(sizeof(g_stage)>=SHEET_POOL/8,"density partition");
_Static_assert(sizeof(g_stage)>=SS_OPT_CAUSTIC_CELLS*4*sizeof(float),"beam map");
_Static_assert(sizeof(g_stage)>=FILM_AREA*sizeof(float),"film");
static __attribute__((noinline)) Support combine_support(Support a,Support b){
    if(!a.x1)return b;
    if(!b.x1)return a;
    return (Support){lo(a.x0,b.x0),lo(a.y0,b.y0),lo(a.z0,b.z0),
                     hi(a.x1,b.x1),hi(a.y1,b.y1),hi(a.z1,b.z1)};
}
/* Byte-level comparison also respects the sign of zero in float fields.
 * x0 and x1 are byte offsets, rounded out to whole texels and to the
 * four-byte row alignment required by the density sampler. */
static __attribute__((noinline)) Support occupied_box(const uint8_t *field,int stride,int slice_bytes,int depth,
                                   int x0,int x1,int y0,int y1,int bytes){
    int left=x1,right=0,bottom=y1,top=0,front=depth,back=0;
    for(int z=0;z<depth;z++){
        const uint8_t *row=field+z*slice_bytes+y0*stride;
        for(int y=y0;y<y1;y++,row+=stride){
            int a=x0,b=x1;
            while(a+16<=b && !wasm_v128_any_true(wasm_v128_load(row+a)))a+=16;
            if(a==b)continue;
            while(a+16<=b && !wasm_v128_any_true(wasm_v128_load(row+b-16)))b-=16;
            while(a<b && !row[a])a++;
            if(a==b)continue;
            while(!row[b-1])b--;
            left=lo(left,a);right=hi(right,b);
            bottom=lo(bottom,y);top=hi(top,y+1);
            front=lo(front,z);back=z+1;
        }
    }
    if(!right)return (Support){0};
    int align=hi(bytes,4);
    return (Support){(left&-align)/bytes,bottom,front,((right+align-1)&-align)/bytes,top,back};
}

typedef struct {
    uint16_t width,height,capacity,first,last;
} Admission;
/* Slots 0 to 2 are the clipped fields below. Slot 3 is the contained
 * surface, which has no clipping support of its own. */
static Admission prior_support[4];
/* Only volume needs the previous nonzero support. A pair of disjoint
 * boxes in each band may divide along x or y. Keep both descriptions
 * of the one admitted volume, so either partition can clear an old
 * deposit on a later date. No previous sample values are needed. */
static Support prior_x[MAX_BOXES],prior_y[MAX_BOXES],split_y[MAX_BOXES];
/* A direct crop rounds height to 16. Paged volumes use SHEET_ROW.
 * In either case half a height band fits SHEET_POOL/8. */
_Static_assert(SHEET_ROW%8==0,"volume band height");
/* A lens can move between observations. Only material preparation
 * changes these boxes and the matching clipping planes. */
static Support field_support[3][MAX_BOXES];
static inline unsigned field_index(int plane){return plane==5?2:plane-1;}
static inline int partitions(int plane){
    if(plane==2 && plate.plane[2].width>=16)return MAX_BOXES;
    if(plane==1 || (plane==5 && plate.plane[5].width==FILM_SIDE))return 4;
    return 0;
}
static void describe_support(int plane){
    int count=partitions(plane);
    if(!count)return;
    const typeof(plate.plane[0]) *p=&plate.plane[plane];
    const uint8_t *src=(const uint8_t *)(uintptr_t)p->ptr;
    int bytes=p->channels?p->channels*4:1;
    int stride=p->width*bytes,plane_bytes=stride*p->height;
    int w=stride/(count/4),h=p->height/4;
    Support *rows=field_support[field_index(plane)];
    for(int i=0;i<count;i++){
        int x=(i/4)*w,y=(i%4)*h;
        if(plane==2){
            // Scan each row once. The union of the two half bands is
            // exactly the former support used by the ray traversal.
            Support a=occupied_box(src,stride,plane_bytes,p->depth,x,x+w,y,y+h/2,bytes);
            Support b=occupied_box(src,stride,plane_bytes,p->depth,x,x+w,y+h/2,y+h,bytes);
            rows[i]=combine_support(a,b);
            int j=2*(i%4);
            split_y[j]=i<4?a:combine_support(a,split_y[j]);
            split_y[j+1]=i<4?b:combine_support(b,split_y[j+1]);
        }else rows[i]=occupied_box(src,stride,plane_bytes,p->depth,x,x+w,y,y+h,bytes);
    }
}
/* The eight windows fold into four height bands. A trilinear sample
 * with nonzero density has a nonzero node within one lattice interval
 * along each axis. Two cells enclose that reach and the floating-point
 * error in the intersection. Keep all limits in the existing lens.
 * For the 2D wet layer the coordinates stay in the table frame. */
/* Keep the smaller optical supports before the upload grants coalesce.
 * The same xor comparison admits both. Each includes removed light. */
enum { BEAM_BANDS=16 };
static Support beam_change[BEAM_BANDS];
static int mapped_light;
static void field_supports(void){
    mapped_light=0;
    for(int i=84;i<128;i++)plate.lens[i]=0;
    describe_support(1);describe_support(2);describe_support(5);
    for(int i=0;i<4;i++){
        if(plate.lens[39]==2){
            Support a=combine_support(field_support[1][i],field_support[1][i+4]);
            float *p=plate.lens+84+i;
            if(a.x1){
                p[0]=(a.x0+crop_x-2)/512.f;p[4]=(a.x1+crop_x+1)/512.f;
                p[8]=(a.y0+crop_y-2)/512.f;p[12]=(a.y1+crop_y+1)/512.f;
                p[16]=(a.z0+crop_z-2)/512.f;p[20]=(a.z1+crop_z+1)/512.f;
            }
        }
        if(film.peak>0){
            Support a=field_support[2][i];
            float *p=plate.lens+108+i;
            if(a.x1){
                p[0]=film.x+film.cell*(a.x0-2);p[4]=film.x+film.cell*(a.x1+1);
                p[8]=film.z+film.cell*(a.y0-2);p[12]=film.z+film.cell*(a.y1+1);
            }
        }
    }
}

/* The exact words last accepted by the receiving texture of each planar
 * float field. They change only inside ss_plate_boxes, by the boxes it
 * grants. Preparation, a camera move and an unsampled plane leave them
 * as the display holds them. They describe the display, not the water:
 * no step, inverse, branch or digest reads them. */
typedef struct {
    uint8_t surface[sizeof g_surf_h], light[sizeof g_caustic], film_data[sizeof film.height];
} Receiver;
_Static_assert(sizeof(Receiver)==SS_HELD_BYTES,"one receiver in band tail");
static unsigned released_planes;
void ss_release_plates(void){beams_ready=0;released_planes=(1u<<0)|(1u<<1)|(1u<<5);}
#define SS_HELD ((Receiver *)(void *)(*ss_water_band()+SS_HELD_BEGIN))
#define admitted_surface SS_HELD->surface
#define admitted_light SS_HELD->light
#define admitted_film SS_HELD->film_data
_Static_assert(sizeof admitted_surface==SS_SURF_N*SS_SURF_N*sizeof(float),"surface words");
_Static_assert(sizeof admitted_light==SS_OPT_CAUSTIC_CELLS*4*sizeof(float),"light words");
_Static_assert(sizeof admitted_film==FILM_AREA*sizeof(float),"film words");
_Static_assert(SS_OPT_CAUSTIC_N%4==0 && FILM_SIDE%4==0,"four height bands");
static uint8_t *admitted_field(int plane){
    const typeof(plate.plane[0]) *p=&plate.plane[plane];
    if(p->depth!=1)return 0;
    if(plane==0 && p->channels==1 && p->width==SS_SURF_N && p->height==SS_SURF_N)
        return admitted_surface;
    if(plane==1 && p->channels==4 && p->width==SS_OPT_CAUSTIC_N && p->height==SS_OPT_CAUSTIC_N)
        return admitted_light;
    if(plane==5 && p->channels==1 && p->width==FILM_SIDE && p->height==FILM_SIDE)
        return admitted_film;
    return 0;
}
static inline unsigned delivery_index(int plane){return plane?field_index(plane):3;}
/* The light map and film keep their four height bands. The surface was
 * one upload and stays at most one, so no plane gains a call here. */
static inline int deliveries(int plane){
    if((unsigned)plane>5u)return 0;
    if(admitted_field(plane))return plane?4:1;
    return partitions(plane);
}
/* Bounding box of the bytes in rows y0..y1 that differ from the admitted
 * words. Integer comparison: a change of sign of zero or of a NaN payload
 * is a change. Rounded out to whole texels, as in occupied_box. */
static inline Support changed_box(const uint8_t *field,const uint8_t *held,int stride,
                                  int y0,int y1,int bytes,int first,int last){
    int pitch=last-first;
    int left=pitch,right=0,bottom=y1,top=0;
    const uint8_t *row=field+y0*stride+first,*old=held+y0*pitch;
    for(int y=y0;y<y1;y++,row+=stride,old+=pitch){
        int a=0,b=pitch;
        while(a+16<=b && !wasm_v128_any_true(wasm_v128_xor(
            wasm_v128_load(row+a),wasm_v128_load(old+a))))a+=16;
        if(a==b)continue;
        while(a+16<=b && !wasm_v128_any_true(wasm_v128_xor(
            wasm_v128_load(row+b-16),wasm_v128_load(old+b-16))))b-=16;
        while(a<b && row[a]==old[a])a++;
        if(a==b)continue;
        while(row[b-1]==old[b-1])b--;
        left=lo(left,a);right=hi(right,b);
        bottom=lo(bottom,y);top=y+1;
    }
    int align=hi(bytes,4);
    Support s={0};
    if(right)s=(Support){((first+left)&-align)/bytes,bottom,0,((first+right+align-1)&-align)/bytes,top,1};
    // The admitted field was certified zero on each omitted margin.
    if(first)s=combine_support(s,occupied_box(field,stride,0,1,0,first,y0,y1,bytes));
    if(last<stride)s=combine_support(s,occupied_box(field,stride,0,1,last,stride,y0,y1,bytes));
    return s;
}
/* Outside a granted box the two fields already agree. */
static inline void admit_box(uint8_t *held,const uint8_t *field,int stride,int bytes,Support s){
    int n=bytes*(s.x1-s.x0);
    const uint8_t *at=field+s.y0*stride+s.x0*bytes;
    uint8_t *to=held+s.y0*stride+s.x0*bytes;
    if(n==stride){
        __builtin_memcpy(to,at,n*(s.y1-s.y0));
        return;
    }
    for(int j=s.y0;j<s.y1;j++,at+=stride,to+=stride)__builtin_memcpy(to,at,n);
}

static Support delivery[4][MAX_BOXES];
static inline unsigned box_cells(Support a){
    return (a.x1-a.x0)*(a.y1-a.y0)*(a.z1-a.z0);
}
static inline Support grant(Support *prior,Support current,int empty){
    Support box=empty?current:combine_support(*prior,current);
    *prior=current;
    return box;
}
/* Called only when the receiving display has accepted the optical
 * program. Admission of a different texture starts from known zero.
 * If the boxes cover most of a 2D map, sending the original contiguous
 * rows is cheaper and leaves the same certificate for the next date.
 *
 * A nonzero count with no box is an unchanged field: nothing is sent.
 * Zero still asks the caller for the whole plane. Both leave the
 * admitted words equal to the field, because every word outside the
 * granted boxes was already equal. Only the empty argument can declare
 * the receiver zero. No earlier content of this memory is assumed. */
__attribute__((visibility("default"))) int ss_plate_boxes(int plane,int empty){
    int count=deliveries(plane);
    if(!count)return 0;
    const typeof(plate.plane[0]) *p=&plate.plane[plane];
    unsigned slot=delivery_index(plane);
    uint8_t *held=admitted_field(plane);
    int capacity=plane==2?(int)plate.lens[80]:1;
    Admission *previous=&prior_support[slot];
    if(previous->width!=p->width||previous->height!=p->height||previous->capacity!=capacity)empty=1;
    previous->width=p->width;previous->height=p->height;previous->capacity=capacity;
    int cells=0;
    if(held){
        const uint8_t *src=(const uint8_t *)(uintptr_t)p->ptr;
        int bytes=p->channels*4;
        int stride=p->width*bytes,h=p->height/count;
        // The receiver may still contain nonzero samples after its
        // CPU shadow has been overwritten. Renew the whole plane once.
        unsigned bit=1u<<plane;
        int replace=!empty&&(released_planes&bit);
        released_planes&=~bit;
        if(empty||replace){previous->first=0;previous->last=stride;}
        if(replace){
            __builtin_memcpy(held,src,stride*p->height);
            return 0;
        }
        if(empty)__builtin_memset(held,0,stride*p->height);
        for(int i=0;i<count;i++){
            Support send={0};
            if(plane==1){
                const int rows=SS_OPT_CAUSTIC_N/BEAM_BANDS;
                for(int y=i*h;y<(i+1)*h;y+=rows){
                    Support q=changed_box(src,held,stride,y,y+rows,bytes,previous->first,previous->last);
                    beam_change[y/rows]=q;
                    send=combine_support(send,q);
                }
                mapped_light=!empty;
            }else send=changed_box(src,held,stride,i*h,(i+1)*h,bytes,previous->first,previous->last);
            delivery[slot][i]=send;
            cells+=(send.x1-send.x0)*(send.y1-send.y0);
        }
        if(!cells)return count;
        int compact=previous->last-previous->first!=stride;
        previous->first=0;previous->last=stride;
        if(10u*cells>=7u*p->width*p->height){
            // Keep a single transfer. A compact shadow is also the
            // upload buffer when its omitted columns are bitwise zero.
            Support span=delivery[slot][0];
            for(int i=1;i<count;i++)span=combine_support(span,delivery[slot][i]);
            int a=span.x0*bytes,b=span.x1*bytes;
            if(b-a<stride &&
               (!a||!occupied_box(src,stride,0,1,0,a,0,p->height,bytes).x1) &&
               (b==stride||!occupied_box(src,stride,0,1,b,stride,0,p->height,bytes).x1)){
                previous->first=a;previous->last=b;
                for(unsigned j=0;j<p->height;j++)
                    __builtin_memcpy(held+j*(b-a),src+j*stride+a,b-a);
            }else __builtin_memcpy(held,src,stride*p->height);
            if(b-a==stride && span.y1-span.y0==p->height)return 0;
            delivery[slot][0]=span;
            return 1;
        }
        if(compact)__builtin_memcpy(held,src,stride*p->height);
        else for(int i=0;i<count;i++){
            Support send=delivery[slot][i];
            if(send.x1)admit_box(held,src,stride,bytes,send);
        }
    }else{
        // The only partitioned field without an exact receiver is
        // the volume. Its y bands and lens bounds remain unchanged.
        if(plane!=2)return 0;
        for(int i=0;i<4;i++){
            Support a=grant(prior_x+i,field_support[slot][i],empty);
            Support b=grant(prior_x+i+4,field_support[slot][i+4],empty);
            Support c=grant(prior_y+2*i,split_y[2*i],empty);
            Support d=grant(prior_y+2*i+1,split_y[2*i+1],empty);
            if((c.x1!=0)+(d.x1!=0)<=(a.x1!=0)+(b.x1!=0) &&
               box_cells(c)+box_cells(d)<box_cells(a)+box_cells(b)){
                a=c;b=d;
            }
            delivery[slot][i]=a;
            delivery[slot][i+4]=b;
        }
        return count;
    }
    return count;
}
__attribute__((visibility("default"))) FieldBox *ss_plate_box(int plane,unsigned part){
    if(part>=(unsigned)deliveries(plane))return 0;
    const typeof(plate.plane[0]) *p=&plate.plane[plane];
    const uint8_t *src=(const uint8_t *)(uintptr_t)p->ptr;
    int bytes=p->channels?p->channels*4:1;
    int stride=p->width*bytes,plane_bytes=stride*p->height;
    Support send=delivery[delivery_index(plane)][part];
    if(!send.x1 || send.x1>p->width || send.y1>p->height ||
       send.z1>(plane==2?(unsigned)plate.lens[80]:1u))return 0;
    uint8_t *dst=(uint8_t *)(void *)&g_stage;
    field_box=(FieldBox){(uint32_t)(uintptr_t)dst,send.x0,send.y0,send.z0,
        send.x1-send.x0,send.y1-send.y0,send.z1-send.z0};
    // Whole rows of a 2D map already occupy a contiguous span.
    if(plane!=2 && field_box.w==p->width){
        field_box.ptr=p->ptr+send.y0*stride;
        return &field_box;
    }
    int n=bytes*field_box.w;
    if(plane!=2){
        const Admission *a=&prior_support[delivery_index(plane)];
        if(a->first==send.x0*bytes && a->last==send.x1*bytes){
            field_box.ptr=(uint32_t)(uintptr_t)(admitted_field(plane)+send.y0*n);
            return &field_box;
        }
    }
    /* If a logical stack shrinks, clear the former upper layers now.
     * Reopening those layers on a rewind must recover dry addresses. */
    for(unsigned z=send.z0;z<send.z1;z++){
        if(z>=p->depth){
            __builtin_memset(dst,0,n*field_box.h*(send.z1-z));
            break;
        }
        const uint8_t *at=src+z*plane_bytes+send.y0*stride+send.x0*bytes;
        for(int j=send.y0;j<send.y1;j++,at+=stride,dst+=n)__builtin_memcpy(dst,at,n);
    }
    return &field_box;
}

/* The optical command owns the dependency footprint. Project the supports
 * already used by the contact and light fields into the camera. On each
 * strip keep the union of the previous and present footprints, so a ray
 * also wakes when the last object on it has gone away. No particle walk,
 * readback or saved frame sequence. All projection edges round outwards.
 * The full-width row bound remains independent of these lateral bounds. */
enum { STRIPS=32 };
typedef struct { int left,right; } Span;
static Span present[STRIPS],former[STRIPS],light[STRIPS];
static int stride_y,full_field;
// The table radiance includes a distance-dependent contact term at every
// downward ray. Changing the foot wakes the table, but leaves the sky alone.
static int floor_rows(void){
    const float *c=plate.lens;
    float rise=c[13]*c[15];
    if(!(rise>.0001f) || c[9]!=0)return (int)c[7];
    float cut=.5f*(1+(.0001f-c[5])/rise)*c[7];
    return lo((int)c[7],(hi(0,ss_ifloor(cut))+8)&~1);
}
static void project_box(float x0,float x1,float z0,float z1,float low,float high){
    const float *c=plate.lens;
    if(full_field)return;
    float xMin=1.f,xMax=-1.f,yMin=1.f,yMax=-1.f;
    for(int i=0;i<8;i++){
        float x=(i&1?x1:x0)-c[0],y=(i&2?high:low)-c[1],z=(i&4?z1:z0)-c[2];
        float depth=c[4]*x+c[5]*y+c[6]*z;
        // Each projected coordinate is linear-fractional on a convex
        // box. Its extrema are at corners only in front of the eye.
        if(!(depth>.03f)){full_field=1;return;}
        float u=(c[8]*x+c[9]*y+c[10]*z)/(depth*c[11]);
        float v=(c[12]*x+c[13]*y+c[14]*z)/(depth*c[15]);
        xMin=ss_fmin(u,xMin);xMax=ss_fmax(u,xMax);
        yMin=ss_fmin(v,yMin);yMax=ss_fmax(v,yMax);
    }
    // The neighbouring derivative quads and the rounded silhouette
    // belong to the observation as well. Keep edge-clamped guard rays.
    int a=hi(0,ss_ifloor((1+ss_fmax(-1,xMin))*.5f*c[3])-6)&~1;
    int b=lo((int)c[3],(ss_ifloor((1+ss_fmin(1,xMax))*.5f*c[3])+8)&~1);
    int bottom=hi(0,ss_ifloor((1+ss_fmax(-1,yMin))*.5f*c[7])-6);
    int top=lo((int)c[7],ss_ifloor((1+ss_fmin(1,yMax))*.5f*c[7])+8);
    for(int j=bottom/stride_y;j*stride_y<top;j++){
        present[j].left=lo(present[j].left,a);
        present[j].right=hi(present[j].right,b);
    }
}
/* If the eye lies above a box, every ray reaching it must descend by
 * at least the eye clearance over at most the farthest horizontal run.
 * Projection onto the horizontal camera axis only shortens that run.
 * Therefore d.y + clearance/run * dot(d,axis) must be <= 0. This
 * expression is independent of the column and affine in the row. */
static float bound_descent(float current,float x0,float x1,float z0,float z1,float low,float top){
    const float *l=plate.lens;
    project_box(x0,x1,z0,z1,low,top);
    float clearance=l[1]-top-.01f;
    if(!(clearance>0))return -1.f;
    float x=ss_fmax(ss_abs(x0-l[0]),ss_abs(x1-l[0]));
    float z=ss_fmax(ss_abs(z0-l[2]),ss_abs(z1-l[2]));
    float run=ss_sqrt(x*x+z*z)+.02f;
    return ss_fmin(current,clearance/run);
}
static int active_rows(void){
    const float *l=plate.lens;
    int height=(int)l[7];
    if(l[1]<.02f || l[9]!=0 || !(l[15]>0) || !(l[11]>0) || !(l[34]>0) ||
       (l[39]>.5f && !(l[40]>0))){full_field=1;return height;}
    float m=1.f;
    /* The mirror branch of trace() sees the glass and room only.
     * Changes to that geometry invalidate the entire receiver. The
     * refracted path through the water lies in the direct support. */
    if(l[19]>.5f){
        float r=ss_fmax(l[20],l[20]+l[21]*(l[23]+l[27]))+l[22]+l[27]+.01f;
        float half=(l[23]+l[27])*.5f;
        float x=l[16]+l[25]*half,y=l[17]+l[24]*half;
        float rx=ss_abs(l[24])*r+ss_abs(l[25])*half+.01f;
        float ry=ss_abs(l[25])*r+ss_abs(l[24])*half+.01f;
        m=bound_descent(m,x-rx,x+rx,l[18]-r,l[18]+r,y-ry,ss_abs(y)+ry);
    }
    if(l[52]>0)m=bound_descent(m,tree[0][0],tree[0][4],tree[0][2],tree[0][6],tree[0][1],tree[0][5]);
    if(l[39]>.5f){
        if(!(l[40]>0))return height;
        float scale=1/l[40],e=2*l[59];
        m=bound_descent(m,l[36]+l[56]*scale-e,l[36]+l[60]*scale+e,
                        l[38]+l[58]*scale-e,l[38]+l[62]*scale+e,l[37]+l[57]*scale-e,l[37]+l[61]*scale+e);
    }
    if(!(l[34]>0))return height;
    // Direct light already carries the difference from the last receiver.
    // Keep it separate from geometry, whose old support is still needed.
    for(int i=0;i<STRIPS;i++){light[i]=present[i];present[i]=(Span){(int)l[3],0};}
    float pixel=1/l[34];
    for(int i=0;i<(mapped_light?BEAM_BANDS:4);i++){
        Support a=mapped_light?beam_change[i]:field_support[0][i];
        if(a.x1)m=bound_descent(m,l[32]+(a.x0-2)*pixel,l[32]+(a.x1+1)*pixel,
                                 l[33]+(a.y0-2)*pixel,l[33]+(a.y1+1)*pixel,0,0);
    }
    for(int i=0;i<STRIPS;i++){
        Span t=light[i];light[i]=present[i];present[i]=t;
    }
    for(int i=0;i<4;i++){
        if(l[71]>0 && field_support[2][i].x1)
            m=bound_descent(m,l[108+i],l[112+i],l[116+i],l[120+i],0,l[71]);
    }
    if(!(m>0))return height;
    float f=l[5]+m*(l[10]*l[4]-l[8]*l[6]);
    float up=l[13]+m*(l[10]*l[12]-l[8]*l[14]);
    if(!(up*l[15]>.05f))return height;
    float limit=.5f*height*(1+(.002f-f)/(up*l[15]));
    if(!(limit<height))return height;
    /* Whole derivative quads, including the two-ray reconstruction halo. */
    return lo(height,(hi(0,ss_ifloor(limit))+6)&~1);
}
static struct {
    uint32_t words[31];
    int rows,kind,wet;
} previous_view;
__attribute__((visibility("default"))) int ss_plate_clip(int kind,int reset){
    int w=(int)plate.lens[3],h=(int)plate.lens[7];
    stride_y=2*hi(1,(h+2*STRIPS-1)/(2*STRIPS));
    full_field=0;
    for(int j=0;j<STRIPS;j++)present[j]=(Span){w,0};
    int current=active_rows(),wet=plate.lens[71]>0;
    uint32_t words[31];
    __builtin_memcpy(words,plate.lens,28*sizeof(float));
    __builtin_memcpy(words+28,plate.lens+32,3*sizeof(float));
    int changed=reset||!mapped_light||kind!=previous_view.kind||wet!=previous_view.wet;
    /* These words fix eye, basis, lens, extent, and vessel contact
     * illumination on the whole table. A force or branch is never
     * sufficient to claim equality of the optical inputs. */
    int foot=0;
    for(unsigned i=0;i<31;i++){
        int diff=words[i]!=previous_view.words[i];
        if(i<16)changed|=diff;
        else foot|=diff;
        previous_view.words[i]=words[i];
    }
    // On the contained path, silhouette() evaluates the derivatives of
    // both rim roots before selecting an edge. At a double root its
    // coverage can change beyond the solid's projected height. Wake that
    // field on a change of geometry, even if the liquid is still.
    if(kind==1 && foot)changed=1;
    int floor=foot?floor_rows():0;
    int rows=changed?h:hi(floor,hi(current,previous_view.rows));
    for(int j=0;j<STRIPS;j++){
        Span a=former[j],b=full_field?(Span){0,w}:present[j];
        former[j]=b;
        if(!full_field){
            a.left=lo(a.left,light[j].left);
            a.right=hi(a.right,light[j].right);
        }
        present[j]=changed||j*stride_y<floor?(Span){0,w}:(Span){lo(a.left,b.left),hi(a.right,b.right)};
    }
    previous_view.kind=kind;previous_view.wet=wet;previous_view.rows=current;
    return rows;
}

/* The staging area was released by the final texture upload. A single
 * vertex submission expands the disjoint spans into exact pixel ranges.
 * gl_FragCoord still addresses the full physical sensor. */
__attribute__((visibility("default"))) float *ss_plate_wake(int ox,int oy,int w,int h,int rows){
    float *out=(float *)(void *)&g_stage;
    int width=(int)plate.lens[3],height=(int)plate.lens[7];
    int n=0,left=0,right=0,bottom=0,top=0;
    for(int j=0;j<STRIPS;j++){
        Span a=present[j];
        int x0=a.left==0?0:hi(0,a.left-ox);
        int x1=a.right==width?w:lo(w,a.right-ox);
        int y0=j==0?0:hi(0,j*stride_y-oy);
        int y1=(j+1)*stride_y>=height?h:lo(h,(j+1)*stride_y-oy);
        y1=lo(rows,y1);
        if(j*stride_y>=height || x1<=x0 || y1<=y0 || a.left>=a.right)continue;
        if(!n || x0!=left || x1!=right || top!=y0){
            n++;bottom=y0;left=x0;right=x1;
        }
        top=y1;
        out[4*n-3]=(float)left*2/w-1;
        out[4*n-2]=(float)bottom*2/h-1;
        out[4*n-1]=(float)right*2/w-1;
        out[4*n]=(float)top*2/h-1;
    }
    out[0]=(float)n;
    return out;
}
