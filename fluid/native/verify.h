// Instrumentation belongs to the test module. No UI or hot-loop callback.
#ifdef PROBE
API int pressure_count(void){return pressure_active;}
API int pressure_at(int n){
    ApicGrid *a=&sim.apic;
    float *q[8]={a->u,a->v,a->w,a->p,a->div_rhs,a->u_prev,a->v_prev,a->w_prev};
    return n<0||n>7?0:(int)(uintptr_t)q[n];
}
API int pressure_size(int n){
    ApicGrid *a=&sim.apic;
    int q[8]={a->nu,a->nv,a->nw,a->n_cells,a->n_cells,a->nu,a->nv,a->nw};
    return n<0||n>7?0:q[n];
}
API void pressure_turn(int backwards){pressure_lift(&sim.apic,genome[G_REST_DENSITY],transfer_dt,backwards);}
#endif
// Self-contained reversible turn, only when the pressure grid belongs to
// the latest parked physical commit. An old-date query may have a
// different mask. No external field writes, allocations or callbacks.
static uint32_t pressure_check(ApicGrid *a){
    return xor_words(a->u,a->nu*4)^xor_words(a->v,a->nv*4)^xor_words(a->w,a->nw*4)^
        xor_words(a->p,a->n_cells*4)^xor_words(a->div_rhs,a->n_cells*4);
}
API int fluid_pressure_cycle(void){
    if(error||tick!=newest||!tick||pending)return 0;
    ApicGrid *a=&sim.apic;
    uint32_t before=pressure_check(a);
    pressure_lift(a,genome[G_REST_DENSITY],transfer_dt,1);
    int fail=memcmp(a->u,a->u_prev,a->nu*4)||memcmp(a->v,a->v_prev,a->nv*4)||
             memcmp(a->w,a->w_prev,a->nw*4);
    for(int j=0;j<a->n_cells;j++){
        uint32_t p,d;
        memcpy(&p,a->p+j,4);memcpy(&d,a->div_rhs+j,4);
        fail|=!!(p|d);
    }
    pressure_lift(a,genome[G_REST_DENSITY],transfer_dt,0);
    if(fail||before!=pressure_check(a)){error=9;return 0;}
    return 1;
}
API int fluid_pressure_cells(void){return sim.apic.n_cells;}
API int fluid_pressure_active(void){return pressure_active;}
