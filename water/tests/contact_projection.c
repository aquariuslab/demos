// Reference and production paths share initial conditions, not the sum.
// The reference discovers gaps from the two adjacent physical centres.
#include "softspace_rods.c"
static int64_t oracle[D12];
static int32_t exact[LANES];
static int64_t resolved[4*LANES],half[8*LANES],height[4*LANES];
static uint64_t observed;
PORT int configure(uint64_t n,uint32_t faces){
    if(n<24 || (n&1u) || n>SITES || !faces || faces>1000000)return 0;
    sites=n;sheets=faces;count=0;
    if(!ss_mark_flip(2047,faces-1,n-2,37)||!ss_mark_flip(2047,faces-1,n-4,19))return 0;
    if(!ss_sheet_edit(faces-1,37,n-3,-17))return 0;
    if(faces==1000){
        /* Each run covers 64 sheets and 8 alternating packet origins.
         * Split it over a half boundary, mask one leaf and place a
         * steering port under another. */
        uint32_t key=93+(3u<<20)+(52u<<26);
        if(!ss_mark_flip(221,key,n-2,29)||!ss_mark_flip(221,key,n-1,247)||
           !ss_mark_flip(221,124,n-4,128)||!ss_mark_flip(221,125,n-3,12)||
           !ss_sheet_edit(130,221,n-4,-22))return 0;
    }
    return 1;
}
PORT uint64_t expanded(uint64_t tick){
    observed=0;
    __builtin_memset(height,0,sizeof height);
    __builtin_memset(half,0,sizeof half);
    __builtin_memset(resolved,0,sizeof resolved);
    for(unsigned c=0;c<D12;c++)oracle[c]=0;
    for(unsigned lane=0;lane<LANES;lane++){
        int64_t thermal=0;
        for(unsigned arc=0;arc<D12;arc++){
            uint64_t start=(sites/2)*arc/D12,stop=(sites/2)*(arc+1)/D12;
            int64_t moment=0;
            for(unsigned z=0;z<sheets;z++){
                for(unsigned t=0;t<2;t++){
                    uint64_t k=2*(tick%(sites/2))+t;
                    for(uint64_t j=start;j<stop;j++){
                        uint64_t i=2*j+t,next=i+1;
                        int64_t left=ss_sheet_position(z,lane,sites,k,i);
                        int64_t right=ss_sheet_position(z,lane,sites,k,next==sites?0:next);
                        if(next==sites)right+=PITCH*sites;
                        int64_t gap=right-left-256;
                        if(gap<=0||gap>=2048)return 0;
                        observed++;
                        moment+=gap-1024;
                        if((sheets==1 && !(sites%16)) || !(sheets%8)){
                            uint64_t h=sheets==1 ? i/(sites/8) : z/(sheets/8);
                            half[lane+LANES*h]+=((arc+lane)&1)?gap-1024:1024-gap;
                            if(sheets>1 && (lane==37 || lane==2047 || lane==221)){
                                /* Compare actual opposing centres before and
                                 * after the intervention. No cut or prefix. */
                                uint32_t save=count;
                                uint64_t word=edits[lane];
                                count=0;edits[lane]=0;
                                int64_t a=ss_sheet_position(z,lane,sites,k,i);
                                int64_t b=ss_sheet_position(z,lane,sites,k,next==sites?0:next);
                                if(next==sites)b+=PITCH*sites;
                                count=save;edits[lane]=word;
                                int64_t diff=(right-left)-(b-a);
                                int64_t y=2*(int64_t)(z%(sheets/8))+1-sheets/8;
                                height[lane+LANES*(h/2)]+=y*(((arc+lane)&1)?diff:-diff);
                            }
                        }
                        // Read the owner from the actual left site's material
                        // coordinate. Diagnostic 2- and 3-sheet runs check the
                        // lane, since those are not physical population tiers.
                        if(sheets==1 || !(sheets%4)){
                            uint64_t q=sheets==1 ? i/(sites/4) : z/(sheets/4);
                            resolved[lane+LANES*q]+=((arc+lane)&1)?gap-1024:1024-gap;
                        }
                    }
                }
            }
            oracle[arc]+=moment;
            thermal+=((arc+lane)&1)?moment:-moment;
        }
        exact[lane]=(int32_t)thermal;
    }
    return observed;
}
PORT void contract(uint64_t tick){ss_rod_begin(tick);}
PORT int equal(void){
    for(int i=0;i<D12;i++)if(oracle[i]!=receipts[i])return -(i+1);
    for(int i=0;i<LANES;i++)if(exact[i]!=ss_rod_channel(i))return i+1;
    if((sheets==1 && !(sites%8)) || !(sheets%4)){
        for(int i=0;i<4*LANES;i++)if(resolved[i]!=ss_rod_parcel_exact(i))return i+1+LANES;
    }
    if((sheets==1 && !(sites%16)) || !(sheets%8)){
        for(unsigned h=0;h<8;h++)for(unsigned lane=0;lane<LANES;lane++)
            if(half[lane+LANES*h]!=ss_rod_half_exact(lane+LANES*(h/2),h%2))
                return 1+5*LANES+lane+LANES*h;
    }
    if(sheets==1 || !(sheets%8)){
        for(unsigned i=0;i<4*LANES;i++)
            if(height[i]!=ss_rod_lever_exact(i))return 1+13*LANES+i;
    }
    return 0;
}
PORT unsigned span_cost(uint64_t tick,unsigned n){
    unsigned check=0;
    for(unsigned i=0;i<n;i++){
        ss_rod_begin(tick+i);
        check=check*33+(unsigned)receipts[i%12];
    }
    return check;
}
