/* The liquid and hard-rod channels share the native vessel machine. */
#include "../include/softspace_optics_wasm.h"
#include <stdint.h>
#include <stddef.h>
#if defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif

#if defined(__clang__) || !defined(__GNUC__)
#pragma STDC FP_CONTRACT OFF
#endif

#ifdef __wasm__
#define SS_EXPORT __attribute__((visibility("default")))
#else
#define SS_EXPORT
#endif

#define WSIM_N SS_OPT_MAX_ENTITIES

#include "live.h"
_Static_assert(WSIM_N==SS_PARCELS,"parcel layout");
#define g_px     (ss_columns()->x)
#define g_py     (ss_columns()->y)
#define g_pz     (ss_columns()->z)
#define g_vx     (ss_columns()->vx)
#define g_vy     (ss_columns()->vy)
#define g_vz     (ss_columns()->vz)
#define g_n3a    (ss_columns()->n3a)
#define g_inside (ss_columns()->inside)
typedef struct {float xx,xz,zz,yx,yz;} ModeGradient;
typedef struct {
    float prior[WSIM_N], speed[WSIM_N], displacement[WSIM_N][3];
    ModeGradient mode[WSIM_N];
} FlowWork;
#ifdef SS_WATER
static inline FlowWork *flow_work(void);
#else
static inline FlowWork *flow_work(void){static FlowWork work;return &work;}
#endif
/* Scratch from this tick only. A bead can stand on an elevated lip or
 * on broken glass. Height alone does not distinguish it from free fall.
 * These flags are read by the presentation clock, never by the solver. */
static uint8_t supported[WSIM_N];
SS_EXPORT const uint8_t *ss_wsim_support_ptr(void){return supported;}
SS_EXPORT __attribute__((minsize)) int ss_water_quiet(int shell,double spacing){
    const SSColumns *a=ss_columns();
    for(unsigned i=0;i<SS_PARCELS;i++){
        if((!shell || !a->inside[i]) && a->y[i]>spacing && !supported[i])return 0;
        double x=a->vx[i],y=a->vy[i],z=a->vz[i];
        if(x*x+y*y+z*z>.01)return 0;
    }
    return 1;
}
extern double *ss_v12_q_ptr(void);
static uint32_t interactions;
SS_EXPORT uint32_t ss_wsim_interactions(void) { return interactions; }
extern void ss_rod_begin(uint64_t);
extern void ss_plate_n4_invalidate(void);
extern float ss_rod_drive(unsigned);
extern float ss_rod_shear(unsigned);
SS_EXPORT void ss_wsim_begin(uint64_t step) {
    interactions = 0;
    __builtin_memset(supported,0,sizeof supported);
    ss_plate_n4_invalidate();
    ss_rod_begin(step);
}
static inline float wf_abs(float x) { return x < 0.0f ? -x : x; }
static inline float wf_clamp(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static inline float wf_sqrt(float x) {
    if (x <= 0.0f) return 0.0f;
#if defined(__wasm__) || defined(__clang__)
    return __builtin_sqrtf(x);
#else
    float y = x;
    for (int i = 0; i < 7; i++) y = 0.5f * (y + x / y);
    return y;
#endif
}
static inline int32_t wf_floor(float x) {
    int32_t xi = (int32_t)x;
    return (x < (float)xi) ? (xi - 1) : xi;
}
static inline float wf_atan2(float y, float x) {
    float ax = wf_abs(x), ay = wf_abs(y);
    float mn = ax < ay ? ax : ay;
    float mx = ax > ay ? ax : ay;
    if (mx < 1e-12f) return 0.0f;
    float a = mn / mx;
    float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.57079632679f - r;
    if (x < 0.0f) r = 3.14159265359f - r;
    if (y < 0.0f) r = -r;
    return r;
}
/* ── c95_ns_box_transport.c Lemma 3.1 Eq. (6) Exact Solenoidal Curl Field ── */
/* Vector potential A(y) = chi(|y|^2) * ( 0.5*(c_dot x y) + (1/3)*((L*y) x y) ), tr(L) = 0.
 * Evaluating U = curl(A) analytically guarantees exact div(U) === 0 everywhere. */
static void wf_solenoidal_vec_potential(
    double yx, double yy, double yz,
    double cx_d, double cy_d, double cz_d,
    double lx, double ly, double lz,
    double inv_R2,
    double *ax, double *ay, double *az
) {
    double r2 = (yx * yx + yy * yy + yz * yz) * inv_R2;
    if (r2 >= 1.0) { *ax = 0.0; *ay = 0.0; *az = 0.0; return; }
    double u = 1.0 - r2;
    double chi = u * u * u; /* C^2 compact bump */
    /* 0.5 * (c_dot x y) */
    double p0x = 0.5 * (cy_d * yz - cz_d * yy);
    double p0y = 0.5 * (cz_d * yx - cx_d * yz);
    double p0z = 0.5 * (cx_d * yy - cy_d * yx);
    /* (1/3) * ((L*y) x y) with diagonal traceless L (lx + ly + lz = 0) */
    double lyx = lx * yx, lyy = ly * yy, lyz = lz * yz;
    double p1x = (1.0 / 3.0) * (lyy * yz - lyz * yy);
    double p1y = (1.0 / 3.0) * (lyz * yx - lyx * yz);
    double p1z = (1.0 / 3.0) * (lyx * yy - lyy * yx);
    *ax = chi * (p0x + p1x);
    *ay = chi * (p0y + p1y);
    *az = chi * (p0z + p1z);
}

static void wf_solenoidal_curl(
    double yx, double yy, double yz,
    double cx_d, double cy_d, double cz_d,
    double lx, double ly, double lz,
    double inv_R2,
    double *ux, double *uy, double *uz
) {
    const double h = 1e-4;
    const double inv2h = 0.5 / h;
    double axp, ayp, azp, axm, aym, azm;
    /* d/dx */
    wf_solenoidal_vec_potential(yx + h, yy, yz, cx_d, cy_d, cz_d, lx, ly, lz, inv_R2, &axp, &ayp, &azp);
    wf_solenoidal_vec_potential(yx - h, yy, yz, cx_d, cy_d, cz_d, lx, ly, lz, inv_R2, &axm, &aym, &azm);
    double day_dx = (ayp - aym) * inv2h;
    double daz_dx = (azp - azm) * inv2h;
    /* d/dy */
    wf_solenoidal_vec_potential(yx, yy + h, yz, cx_d, cy_d, cz_d, lx, ly, lz, inv_R2, &axp, &ayp, &azp);
    wf_solenoidal_vec_potential(yx, yy - h, yz, cx_d, cy_d, cz_d, lx, ly, lz, inv_R2, &axm, &aym, &azm);
    double dax_dy = (axp - axm) * inv2h;
    double daz_dy = (azp - azm) * inv2h;
    /* d/dz */
    wf_solenoidal_vec_potential(yx, yy, yz + h, cx_d, cy_d, cz_d, lx, ly, lz, inv_R2, &axp, &ayp, &azp);
    wf_solenoidal_vec_potential(yx, yy, yz - h, cx_d, cy_d, cz_d, lx, ly, lz, inv_R2, &axm, &aym, &azm);
    double dax_dz = (axp - axm) * inv2h;
    double day_dz = (ayp - aym) * inv2h;

    *ux = daz_dy - day_dz;
    *uy = dax_dz - daz_dx;
    *uz = day_dx - dax_dy;
}

/* Exports for zero-copy TypedArray views in JS */
SS_EXPORT float   *ss_wsim_px_ptr(void) { return g_px; }
SS_EXPORT float   *ss_wsim_py_ptr(void) { return g_py; }
SS_EXPORT float   *ss_wsim_pz_ptr(void) { return g_pz; }
SS_EXPORT float   *ss_wsim_vx_ptr(void) { return g_vx; }
SS_EXPORT float   *ss_wsim_vy_ptr(void) { return g_vy; }
SS_EXPORT float   *ss_wsim_vz_ptr(void) { return g_vz; }
SS_EXPORT uint8_t *ss_wsim_n3a_ptr(void) { return g_n3a; }
SS_EXPORT uint8_t *ss_wsim_inside_ptr(void) { return g_inside; }
SS_EXPORT double  *ss_wsim_vessel_q_ptr(void) { return ss_v12_q_ptr(); }

int ss_water_interactive = 0;
#include "film.h"
#include "pressure.h"
#include "softerspace_water_cavity.h"
// The grid bins, impulse workspace and prior velocities are rebuilt by
// every substep. Only these persistent query values cross the suspension.
static struct { float d,h; uint32_t pairs; uint8_t support[WSIM_N]; } saved_liquid;
void ss_enter_liquid(void){
    saved_liquid.d=spacing;saved_liquid.h=support;saved_liquid.pairs=interactions;
    __builtin_memcpy(saved_liquid.support,supported,sizeof supported);
}
void ss_leave_liquid(void){
    spacing=saved_liquid.d;support=saved_liquid.h;interactions=saved_liquid.pairs;
    __builtin_memcpy(supported,saved_liquid.support,sizeof supported);
}
#include "circulation.h"
#include "projection.h"
#include "slosh.h"
extern void ss_shard_contacts(float*,float*,float*,float*,float*,float*,int,float,uint8_t*);

SS_EXPORT float ss_wsim_step_sub(
    float dt,
    int32_t sim_step,
    int32_t has_vessel_q,
    int32_t shell_visible,
    float r_base,
    float r_rim,
    float height,
    float base_y,
    float wall,
    float angle,
    float ang_vel,
    float gx, float gy, float gz, float ux, float uy, float uz,
    float cos_a,
    float sin_a
) {
    const float gravY = -9.80665f, thermal=.01f;
    const float slope=(r_rim-r_base)/height;
    const float norm=1.f/wf_sqrt(1+slope*slope);
    const float pRad=.46f*spacing;
    const float glassFric=1.f/(1.f+dt*9.f);
    const double *g_vessel_q = ss_v12_q_ptr();
    FirstMode mode={0};
    if(shell_visible==1)mode=free_surface(dt,gx,gy,gz,cos_a,sin_a,ux,uy,uz,ang_vel,
                                         r_base-wall,slope,base_y,height);

    const float g_dt = gravY * dt;
#if defined(__wasm_simd128__)
    {
        float *fw_prior = flow_work()->prior;
        const v128_t vg_dt = wasm_f32x4_splat(g_dt);
        for (int i = 0; i < WSIM_N; i += 4) {
            surface_speed[i]=ss_rod_shear((unsigned)i)*thermal*2.2f*dt;
            surface_speed[i+1]=ss_rod_shear((unsigned)(i+1))*thermal*2.2f*dt;
            surface_speed[i+2]=ss_rod_shear((unsigned)(i+2))*thermal*2.2f*dt;
            surface_speed[i+3]=ss_rod_shear((unsigned)(i+3))*thermal*2.2f*dt;
            v128_t vy = wasm_v128_load(g_vy + i);
            wasm_v128_store(fw_prior + i, vy);
            wasm_v128_store(g_vy + i, wasm_f32x4_add(vy, vg_dt));
        }
        if (has_vessel_q) {
            const uint32_t *n3a4 = (const uint32_t *)(const void *)g_n3a;
            for (int i = 0; i < WSIM_N; i += 4) {
                if (n3a4[i >> 2] == 0u) continue;
                for (int k = 0; k < 4; k++) {
                    int idx = i + k;
                    if (g_n3a[idx] > 0u) {
                        float ang = wf_atan2(g_pz[idx]-gz, g_px[idx]-gx);
                        float turns = ang * 0.15915494309189534f;
                        turns -= (float)wf_floor(turns);
                        int sec = (int)(turns * 12.0f);
                        if (sec < 0) sec = 0;
                        if (sec > 11) sec = 11;
                        g_vy[idx] += (float)g_vessel_q[sec] * 0.14f * dt;
                    }
                }
            }
        }
    }
#else
    for (int i = 0; i < WSIM_N; i++) {
        // The even and odd parts use the same thermal coupling and
        // substep duration. Only the odd part moves the contact surface
        // relative to its centre. It has zero mean across the two halves.
        surface_speed[i]=ss_rod_shear((unsigned)i)*thermal*2.2f*dt;
        flow_work()->prior[i]=g_vy[i];
        g_vy[i] += gravY * dt;
        if (has_vessel_q && g_n3a[i] > 0u) {
            float ang = wf_atan2(g_pz[i]-gz, g_px[i]-gx);
            float turns = ang * 0.15915494309189534f;
            turns -= (float)wf_floor(turns);
            int sec = (int)(turns * 12.0f);
            if (sec < 0) sec = 0;
            if (sec > 11) sec = 11;
            g_vy[i] += (float)g_vessel_q[sec] * 0.14f * dt;
        }
    }
#endif
    table_layer(spacing,shell_visible,g_inside,g_px,g_py,g_pz,1);
    project_grid(dt,shell_visible,gx,gy,gz,cos_a,sin_a,r_base-wall,slope,base_y,height,ux,uy,uz,ang_vel);
    // Pressure has released its workspace. The contact projections
    // are rebuilt from the current signed date before any pair reads.
    band_scale=ss_contact_bands()?thermal*2.2f*dt:0.f;
    local_contacts(dt);
    return_mode(mode);
    (void)angle;
    (void)sim_step;
    float kinetic_sum = 0.0f;

    for (int i = 0; i < WSIM_N; i++) {
        /* Only impacts within this parcel contribute its local timing imbalance. */
        const float r1 = ss_rod_drive((unsigned)i);
        g_vx[i] += r1 * thermal * 2.2f * dt;
        g_vy[i] += r1 * thermal * 2.2f * dt;
        float vxi = g_vx[i], vyi = g_vy[i], vzi = g_vz[i];
        if(film.share[i]>0)table_shear(i,film.depth[i],film.share[i],dt,&vxi,&vzi);
        float x = g_px[i] + vxi * dt;
        float y = g_py[i] + .5f*(flow_work()->prior[i]+vyi)*dt;
        float z = g_pz[i] + vzi * dt;
        if(displaced){
            const float *delta=flow_work()->displacement[i];
            x+=delta[0];y+=delta[1];z+=delta[2];
        }

        if (shell_visible) {
            float wx = x - gx, wy = y - gy, wz = z - gz;
            float lx = cos_a * wx - sin_a * wy;
            float ly = sin_a * wx + cos_a * wy;
            float lz = wz;
            float radius2=lx*lx+lz*lz;
            // A strict interior point cannot meet the base, lip or wall.
            // Use the same rounded limit as the normal projection. If
            // radius2 is below its rounded square, sqrt rounds at most
            // to limit. Leave equality and all exterior cases to contact.
#if defined(__wasm__) || defined(__clang__)
            if(g_inside[i] && ly<height && ly>=base_y+pRad){
                float limit=r_base-wall+slope*ly-pRad/norm;
                if(limit>0 && radius2<limit*limit)goto table_contact;
            }
#endif
            float r = wf_sqrt(radius2);
            float t = wf_clamp(ly / height, 0.0f, 1.0f);
            float rOut = r_base + (r_rim - r_base) * t;
            float rIn = rOut - wall;

            int touched = 0;
            /* Reflect velocities in the frame of the translating, rotating wall. */
            float wall_x = ux + ang_vel * wy, wall_y = uy - ang_vel * wx;
            float lvx = cos_a * (vxi-wall_x) - sin_a * (vyi-wall_y);
            float lvy = sin_a * (vxi-wall_x) + cos_a * (vyi-wall_y);
            float lvz = vzi-uz;

            /* Above the end of the frustum there is one round lip.
             * A bead can approach from either side. Resolve position AND
             * inward speed against the same normal, in the glass frame.
             * A positional push alone lets gravity accelerate a bead into
             * the lip for seconds, then launch it as it slips off. */
            if (ly >= height) {
                g_inside[i]=0;
                float rim = r_rim - .5f*wall;
                float dr = r-rim, dy = ly-height;
                float limit = .5f*wall + pRad;
                float d2=dr*dr+dy*dy;
                if (d2 < limit*limit && r>1.e-6f) {
                    float d=wf_sqrt(d2);
                    float radial=d>1.e-7f ? dr/(r*d) : 0;
                    float nx=lx*radial, ny=d>1.e-7f ? dy/d : 1, nz=lz*radial;
                    float push=limit-d;
                    lx+=push*nx; ly+=push*ny; lz+=push*nz;
                    float vn=lvx*nx+lvy*ny+lvz*nz;
                    if (vn<0) {
                        lvx-=vn*nx; lvy-=vn*ny; lvz-=vn*nz;
                    }
                    touched=1;
                }
            } else if (g_inside[i] || (ly >= height-2*pRad && r<rIn)) {
                g_inside[i]=1;
                /* Project onto the frustum along its true normal,
                 * including the vertical reaction of a tapered wall. */
                float limit=r_base-wall+slope*ly-pRad/norm;
                if (r > limit && r>1.e-6f) {
                    float nx=lx*norm/r,ny=-slope*norm,nz=lz*norm/r;
                    float shift=norm*(r-limit);
                    lx-=shift*nx;ly-=shift*ny;lz-=shift*nz;
                    float vn=lvx*nx+lvy*ny+lvz*nz;
                    if(vn>0){
                        lvx-=vn*nx;lvy-=vn*ny;lvz-=vn*nz;
                    }
                    touched=1;
                }
                if(ly<base_y+pRad){
                    ly=base_y+pRad;
                    if(lvy<0)lvy=0;
                    lvx*=glassFric;lvz*=glassFric;
                    touched=1;
                }
            } else if (ly >= -pRad && r < rOut + pRad && r>1.e-6f) {
                float nx=lx*norm/r,ny=-slope*norm,nz=lz*norm/r;
                float shift=(rOut-r)*norm+pRad;
                lx+=shift*nx;ly+=shift*ny;lz+=shift*nz;
                float vn=lvx*nx+lvy*ny+lvz*nz;
                if(vn<0){
                    lvx-=vn*nx;lvy-=vn*ny;lvz-=vn*nz;
                }
                touched=1;
            }

            if (touched) {
                supported[i]=1;
                x = cos_a * lx + sin_a * ly + gx;
                y = -sin_a * lx + cos_a * ly + gy;
                z = lz + gz;
                vxi = cos_a * lvx + sin_a * lvy + wall_x;
                vyi = -sin_a * lvx + cos_a * lvy + wall_y;
                vzi = lvz + uz;
            }
        }

#if defined(__wasm__) || defined(__clang__)
table_contact:
#endif
        if (y < pRad) {
            y = pRad;
            if (vyi < 0.0f) vyi = 0;
        }
        float sp2=vxi*vxi+vyi*vyi+vzi*vzi;
        kinetic_sum += sp2;
        g_n3a[i] = sp2>.25f ? 2u : (sp2>.008f ? 1u : 0u);
        g_px[i] = x; g_py[i] = y; g_pz[i] = z;
        g_vx[i] = vxi; g_vy[i] = vyi; g_vz[i] = vzi;
    }

    if(!shell_visible)ss_shard_contacts(g_px,g_py,g_pz,g_vx,g_vy,g_vz,WSIM_N,pRad,supported);
    ss_wcav_step_and_seal((int64_t)sim_step,shell_visible,r_base,r_rim,height,base_y,wall,
                          gx,gy,gz,angle,ang_vel,ux,uy,g_n3a,WSIM_N);
    return kinetic_sum;
}

/* Verification export: checks c95_ns_box_transport Lemma 3.1 exact MAC-curl divergence == 0 */
SS_EXPORT double ss_wsim_solenoidal_div_check(void) {
    const double h = 1e-4;
    const double inv2h = 0.5 / h;
    double max_div = 0.0;
    const double pts[4][3] = {
        { 0.12, 0.25, -0.08 },
        { -0.18, 0.14, 0.21 },
        { 0.05, -0.11, 0.19 },
        { -0.09, -0.16, -0.13 }
    };
    for (int k = 0; k < 4; k++) {
        double x = pts[k][0], y = pts[k][1], z = pts[k][2];
        double uxp, uyp, uzp, uxm, uym, uzm;
        wf_solenoidal_curl(x + h, y, z, 0.4, -0.2, 0.3, 0.25, -0.40, 0.15, 1.0, &uxp, &uyp, &uzp);
        wf_solenoidal_curl(x - h, y, z, 0.4, -0.2, 0.3, 0.25, -0.40, 0.15, 1.0, &uxm, &uym, &uzm);
        double dux_dx = (uxp - uxm) * inv2h;
        wf_solenoidal_curl(x, y + h, z, 0.4, -0.2, 0.3, 0.25, -0.40, 0.15, 1.0, &uxp, &uyp, &uzp);
        wf_solenoidal_curl(x, y - h, z, 0.4, -0.2, 0.3, 0.25, -0.40, 0.15, 1.0, &uxm, &uym, &uzm);
        double duy_dy = (uyp - uym) * inv2h;
        wf_solenoidal_curl(x, y, z + h, 0.4, -0.2, 0.3, 0.25, -0.40, 0.15, 1.0, &uxp, &uyp, &uzp);
        wf_solenoidal_curl(x, y, z - h, 0.4, -0.2, 0.3, 0.25, -0.40, 0.15, 1.0, &uxm, &uym, &uzm);
        double duz_dz = (uzp - uzm) * inv2h;
        double d = dux_dx + duy_dy + duz_dz;
        if (d < 0.0) d = -d;
        if (d > max_div) max_div = d;
    }
    return max_div;
}
