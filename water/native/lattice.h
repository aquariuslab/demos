/* The two integer sheets are a separate reversible child of the vessel.
 * The twisted horizontal seam changes the sign of the reflected row.
 * Differences need 33 signed bits, including when a site is INT32_MIN.
 * Kicks and drifts are translations modulo 2^32. */
enum { SIDE=32, AREA=SIDE*SIDE };
static int32_t field[2][AREA],momentum[2][AREA];
SS_EXPORT int32_t *ss_lattice_field(void){return field[ss_in_child];}
SS_EXPORT int32_t *ss_lattice_momentum(void){return momentum[ss_in_child];}
static inline int32_t reflected(int32_t n){return (int32_t)(0u-(uint32_t)n);}
static inline void lattice_kick(int32_t *f,int32_t *p,int back){
    for(unsigned z=0;z<SIDE;z++){
        unsigned row=z*SIDE,flip=(SIDE-1-z)*SIDE;
        unsigned north=z?row-SIDE:row,south=z<SIDE-1?row+SIDE:row;
        for(unsigned x=0;x<SIDE;x++){
            unsigned i=row+x;
            int64_t centre=f[i];
            int32_t w=x?f[i-1]:reflected(f[flip+SIDE-1]);
            int32_t e=x<SIDE-1?f[i+1]:reflected(f[flip]);
            uint32_t d=(uint32_t)((w-centre)/4+(e-centre)/4+
                (f[north+x]-centre)/4+(f[south+x]-centre)/4);
            p[i]=(int32_t)(back?(uint32_t)p[i]-d:(uint32_t)p[i]+d);
        }
    }
}
SS_EXPORT void ss_lattice_step(int dir){
    int32_t *f=ss_lattice_field(),*p=ss_lattice_momentum();
    for(int step=0;step<2;step++){
        if(dir>0)lattice_kick(f,p,0);
        for(unsigned i=0;i<AREA;i++)
            f[i]=(int32_t)((uint32_t)f[i]+(uint32_t)dir*(uint32_t)p[i]);
        if(dir<0)lattice_kick(f,p,1);
    }
}

/* A zero kick and a zero drift on both sheets form a fixed point, in
 * both directions. Check the entire pair, even after an external edit.
 * Nontrivial data must traverse the exact ordered map. */
SS_EXPORT void ss_lattice_span(int dir,uint64_t n){
    uint32_t bits=0;
    int32_t *f=ss_lattice_field(),*p=ss_lattice_momentum();
    for(unsigned i=0;i<AREA;i++)bits|=(uint32_t)f[i]|(uint32_t)p[i];
    if(bits)while(n--)ss_lattice_step(dir);
}
