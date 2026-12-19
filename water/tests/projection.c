// clang -O3 -ffp-contract=off tests/projection.c native/film.c -o /tmp/projection -lm
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../native/softspace_water_sim.c"
static SSColumns state;
SSColumns *ss_columns(void){return &state;}

// The projection has no dependence on the other collision systems.
double *ss_v12_q_ptr(void){assert(0);return NULL;}
void ss_rod_begin(uint64_t t){(void)t;assert(0);}
float ss_rod_drive(unsigned i){(void)i;assert(0);return 0;}
float ss_rod_shear(unsigned i){(void)i;assert(0);return 0;}
void ss_shard_contacts(float *x,float *y,float *z,float *u,float *v,float *w,int n,float r,uint8_t *s){
    (void)x;(void)y;(void)z;(void)u;(void)v;(void)w;(void)n;(void)r;(void)s;assert(0);
}

static float initial[GRID_LIMIT],reference[GRID_LIMIT];
static void compare(int count,int outside){
    float omega=outside?1.48f:1.71f;
    memcpy(reference,initial,sizeof initial);
    for(int pass=1;pass<=count;pass++){
        // Independent ordered sweep, including every clamped row.
        for(int j=0;j<active;j++){
            Constraint q=equation[j];
            if(outside && node[q.id].inside)continue;
            float sum=reference[q.adjacent[0]];
            for(int k=1;k<6;k++)sum+=reference[q.adjacent[k]];
            float old=reference[q.id],p=old+omega*((q.rhs+sum)*q.inv-old);
            reference[q.id]=p>0?p:0;
        }
        // Replay the entire prefix to exercise persistent wake bits.
        memcpy(potential,initial,sizeof initial);
        ordered_solve(pass,omega,outside);
        assert(!memcmp(reference,potential,sizeof reference));
    }
}

static void link_rows(int a,int b,int axis){
    equation[a-2].adjacent[2*axis+1]=b;
    equation[b-2].adjacent[2*axis]=a;
}
int main(void){
    // Distinct signed coordinates with an identical full 32-bit hash.
    int a=find_node(0,0,0,0,1);
    int b=find_node((int)0x85ebca77u,0x61c8864f,0,0,1);
    assert(a==2 && b==3 && find_node(0,0,0,0,0)==a);
    assert(find_node((int)0x85ebca77u,0x61c8864f,0,0,0)==b);
    assert(find_node(0,0,0,1,1)==4);
    for(int id=5;id<GRID_LIMIT;id++)assert(find_node(id-4000,-1,id,0,1)==id);
    assert(active==WSIM_N);
    for(int id=5;id<GRID_LIMIT;id++)assert(find_node(id-4000,-1,id,0,0)==id);
    for(int i=0;i<active;i++){
        equation[i].rhs=-.01f;
        equation[i].inv=1.f/6;
    }
    // A lower neighbour must wait one sweep. Higher ones in the same
    // word and across a word boundary must respond immediately.
    for(int i=27;i<36;i++)link_rows(i,i+1,0);
    equation[29-2].rhs=.5f;
    for(int id=30;id<=36;id++)equation[id-2].rhs=0;
    compare(1,1);
    assert(potential[28]==0 && potential[36]>0);
    compare(2,1);
    assert(potential[28]>0);
    // Test both pressure laws across all six directions and both domains.
    for(int i=64;i<GRID_LIMIT-2;i++){
        if((i&31)!=31)link_rows(i,i+1,0);
        if(i+32<GRID_LIMIT-2 && (i&511)<480)link_rows(i,i+32,1);
        if(i+512<GRID_LIMIT-2)link_rows(i,i+512,2);
        if(i%73==0)equation[i-2].rhs=.44f;
        if(i%41==0)equation[i-2].rhs=-.5f;
    }
    link_rows(GRID_LIMIT-2,GRID_LIMIT-1,0);
    equation[WSIM_N-2].rhs=.36f;
    equation[4-2].rhs=.7f;
    compare(12,1);
    assert(potential[4]==0 && potential[GRID_LIMIT-1]>0);
    initial[2]=-0.f;
    initial[68]=.31f;
    initial[77]=.1f;
    compare(28,0);
    assert(potential[4]>0);
    puts("All ordered pressure prefixes, full capacity and hash collisions passed");
}
