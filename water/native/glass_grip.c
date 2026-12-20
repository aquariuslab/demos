/* The pointer and the optical lanes use the same five glass pieces. Only the
 * reachable intersector and camera arithmetic are linked into the machine. */
#include "softspace_optics_wasm.c"

static V3 local, eye, fwd, right, up;
static float depth, grip_angle, aspect, camera_distance;

// Keep room for the outgoing stream on a narrow screen. The same
// camera translation is used for picking, dragging and presentation.
static float framing(float ratio,float sine){
    return .295f*ss_sat((.84f-ratio)/.38f)*sine*sine*sine;
}
static V3 grip_ray(float x, float y) {
    return v3_add(fwd, v3_add(v3_mul(right, (x*2-1)*aspect*.55f), v3_mul(up, (1-y*2)*.55f)));
}
int ss_grab(float x, float y, float ratio, float yaw, float pitch, float zoom,
            float rb, float rr, float h, float base, float wall,
            float angle, float gx, float gy, float gz) {
    g_scene.mode = 1;
    g_uniforms[SS_U_SHELL_VISIBLE] = 1;
    g_uniforms[SS_U_SHELL_RBASE] = rb;
    g_uniforms[SS_U_SHELL_RRIM] = rr;
    g_uniforms[SS_U_SHELL_HEIGHT] = h;
    g_uniforms[SS_U_SHELL_BASE] = base;
    g_uniforms[SS_U_SHELL_WALL] = wall;
    g_uniforms[SS_U_SHELL_ANGLE] = angle;
    g_uniforms[SS_U_SHELL_LIFTY] = gy;
    g_uniforms[SS_U_SHELL_X] = gx;
    g_uniforms[SS_U_SHELL_Z] = gz;
    ss_vessel_setup();
    grip_angle = angle;
    aspect = ratio;
    float d = 3.15f / zoom, cp = ss_cos(pitch);
    camera_distance=d;
    eye = v3(d * ss_sin(yaw)*cp, .48f+d*ss_sin(pitch), d * ss_cos(yaw)*cp);
    fwd = v3_norm(v3_sub(v3(0,.48f,0), eye));
    right = v3_norm(v3(-fwd.z, 0, fwd.x));
    up = v3_cross(right,fwd);
    eye=v3_add(eye,v3_mul(right,framing(aspect,ss_sin(angle))));
    V3 ro = ss_to_local_pt(eye);
    V3 rd = ss_to_local_dir(v3_norm(grip_ray(x,y)));
    SsVHit hit;
    if (!ss_vessel_hit(&g_scene.ves,ro,rd,.05f,SS_M_ALL,&hit)) return 0;
    local = v3_add(ro,v3_mul(rd,hit.t));
    depth = v3_dot(v3_sub(ss_to_world_pt(local),eye),fwd);
    return hit.piece;
}

// A tap travels along the viewing ray to the midplane of the liquid.
// Clamp the lateral offset so that the return flow stays inside the glass.
static float tap_point[3];
__attribute__((visibility("default"))) float *ss_tap_point(float x,float y){
    V3 ray=grip_ray(x,y);
    const SsVessel *v=&g_scene.ves;
    V3 centre=ss_to_world_pt(v3(0,v->h*.5f,0));
    float t=v3_dot(v3_sub(centre,eye),fwd);
    V3 p=ss_to_local_pt(v3_add(eye,v3_mul(ray,t)));
    tap_point[0]=p.x;tap_point[1]=p.y;tap_point[2]=p.z;
    return tap_point;
}
static float pose[8];
float *ss_drag(float x, float y, float turn) {
    const SsVessel *v = &g_scene.ves;
    V3 ray = grip_ray(x,y);
    float a = ss_fmax(-2.85f,ss_fmin(2.85f,grip_angle + turn));
    float s = ss_sin(a), c = ss_cos(a);
    float norm = 1 / ss_sqrt(s*s+c*c);
    s *= norm; c *= norm;
    V3 offset = v3(c*local.x+s*local.y, -s*local.x+c*local.y, local.z);
    /* Lowest support of base disc and rounded lip. Slide toward the eye
     * along this same ray when a constant-depth drag would hit the table. */
    float floor = ss_fmax(ss_abs(s)*v->rb, ss_abs(s)*v->rc - c*v->h + v->rho);
    /* Keep the held point on its ray as the vessel turns through the
     * narrow axis of a portrait screen. Both directions use the same arc. */
    float gain=.31f*ss_sat((.84f-aspect)/.38f);
    float start=ss_sin(grip_angle);
    float extra=camera_distance*((1-gain*start*start)/(1-gain*s*s)-1);
    V3 camera=v3_sub(eye,v3_mul(fwd,extra));
    camera=v3_add(camera,v3_mul(right,framing(aspect,s)-framing(aspect,start)));
    float t=depth+extra;
    float deficit = floor + offset.y - (camera.y + t*ray.y);
    if (deficit > 0 && ss_abs(ray.y) > .001f)
        t = ss_fmax(.45f*depth,ss_fmin(1.7f*depth, t+deficit/ray.y));
    V3 p = v3_sub(v3_add(camera,v3_mul(ray,t)),offset);
    pose[0]=a; pose[1]=p.x; pose[2]=ss_fmax(p.y,floor); pose[3]=p.z;
    pose[4]=local.x; pose[5]=local.y; pose[6]=local.z; pose[7]=t;
    return pose;
}

#include "plate.h"
#include "material.h"
#include "fracture.h"
extern float *ss_wsim_px_ptr(void), *ss_wsim_py_ptr(void), *ss_wsim_pz_ptr(void);
extern float *ss_wsim_vx_ptr(void), *ss_wsim_vy_ptr(void), *ss_wsim_vz_ptr(void);
#include "flight.h"
static void optic_vector(int n,V3 v,float a){
    plate.lens[4*n]=v.x; plate.lens[4*n+1]=v.y;plate.lens[4*n+2]=v.z;plate.lens[4*n+3]=a;
}
#include "film.h"
#include "sheet.h"
#include "pool_light.h"
#include "exposure.h"
/* The same bijection used to integrate liquid volume. Page 0 is dry.
   For 0 <= i < plate.lens[63], pages[sheet_page[i]] == i+1. */
_Static_assert(sizeof(sheet_page[0])==4 && SHEET_SLOTS<=4096 && SHEET_GRID==512*512,
               "water page address format");
__attribute__((visibility("default"))) const int *ss_plate_page_order(void){
    return sheet_page;
}
static uint64_t plate_n4_digest;
static int plate_n4_valid;
void ss_plate_n4_invalidate(void) { plate_n4_valid = 0; }
static uint32_t plate_n4_hits;
__attribute__((visibility("default"))) uint32_t ss_plate_n4_hits(void) { return plate_n4_hits; }

static inline uint64_t compute_world_n4_digest(const float *px, const float *py, const float *pz, const uint8_t *ins) {
    uint64_t h = UINT64_C(0x53534E3457415452) ^ ((uint64_t)body.count << 32) ^ (uint64_t)max_axis;
    const uint32_t *u = (const uint32_t *)(const void *)g_uniforms;
    for (unsigned i = 0; i < SS_U_UNIFORM_COUNT; i++) {
        h ^= (uint64_t)u[i] + UINT64_C(0x9e3779b97f4a7c15);
        h = (h << 17) | (h >> 47);
    }
    const float *pos[3] = { px, py, pz };
    for (unsigned k = 0; k < 3; k++) {
        const uint32_t *w = (const uint32_t *)(const void *)pos[k];
        for (unsigned i = 0; i < SS_OPT_MAX_ENTITIES; i += 4) {
            uint64_t v = ((uint64_t)w[i] << 32) ^ w[i + 1] ^ ((uint64_t)w[i + 2] << 16) ^ w[i + 3];
            h ^= v;
            h *= UINT64_C(0xbf58476d1ce4e5b9);
        }
    }
    const uint64_t *iw = (const uint64_t *)(const void *)ins;
    for (unsigned i = 0; i < SS_OPT_MAX_ENTITIES / 8; i++) {
        h ^= iw[i];
        h = (h << 13) | (h >> 51);
    }
    for (unsigned i = 0; i < body.count; i++) {
        const uint32_t *bw = (const uint32_t *)(const void *)(body.part + i);
        for (unsigned k = 0; k < 12; k++) {
            h ^= (uint64_t)bw[k] + UINT64_C(0x94d049bb133111eb);
            h = (h << 11) | (h >> 53);
        }
    }
    return h ^ (h >> 31);
}

__attribute__((visibility("default"))) OpticalCommand *ss_plate_prepare(void) {
    /* The plate samples exactly the velocities and positions advanced in this machine. */
    g_position[0]=ss_wsim_px_ptr();
    g_position[1]=ss_wsim_py_ptr();
    g_position[2]=ss_wsim_pz_ptr();
    uint64_t n4_dig=compute_world_n4_digest(g_position[0],g_position[1],g_position[2],ss_wsim_inside_ptr());
    if(plate_n4_valid && !released_planes && plate_n4_digest==n4_dig){
        plate_n4_hits++;
        ss_plate_hwm_seal();
        return &plate;
    }
    ss_opt_prepare_scene();
    const SsVessel *v=&g_scene.ves;
    plate.count=0;
    V3 centre=v3_add(g_scene.eye,v3_mul(g_scene.right,framing(g_scene.aspect,v->s)));
    optic_vector(0,centre,g_scene.width);
    optic_vector(1,g_scene.fwd,g_scene.height);
    optic_vector(2,g_scene.right,g_scene.lens_u);
    optic_vector(3,g_scene.up,g_scene.lens);
    optic_vector(4,v3(v->gx,v->gy,v->gz),v->on);
    optic_vector(5,v3(v->rb,v->k,v->wall),v->h);
    optic_vector(6,v3(v->c,v->s,v->base),v->rho);
    if(body.count){
        optic_vector(5,v3(body.rb,body.slope,body.wall),body.height);
        plate.lens[26]=body.base;
    }
    optic_vector(7,v3(g_scene.surf_x0,g_scene.surf_z0,g_scene.surf_inv),g_scene.liquid_on);
    optic_vector(8,v3(g_scene.caust_min_x,g_scene.caust_min_z,g_scene.caust_scale),g_scene.surf_level);
    optic_vector(9,g_scene.bmin,g_scene.has_volume);
    optic_vector(10,g_scene.inv_bsize,g_scene.iso_level);
    optic_vector(11,g_scene.sig_a,g_scene.n_liq);
    optic_vector(12,v3(v->rc,v->y_to,v->y_ti),g_scene.surf_top);
    wet_surface(g_uniforms[SS_U_SPLAT_RAD]/1.32f);
    bind_plane(g_surf_h,SS_SURF_N,SS_SURF_N,1,1,1);
    bind_plane(g_caustic,SS_OPT_CAUSTIC_N,SS_OPT_CAUSTIC_N,1,4,1);
    float pitch=g_uniforms[SS_U_SPLAT_RAD]/1.32f;
    table_layer(pitch,v->on,ss_wsim_inside_ptr(),g_position[0],g_position[1],g_position[2],0);
    optic_vector(17,v3(film.x,film.z,film.cell),film.peak);
    optic_vector(18,v3((float)film.equivalent,0,0),0);
    sheet_field();
    project_discharge();
    bind_plane(atlas,row_width,row_height,depth_used,0,1);
    prepare_fragments();
    ss_blur_map();
    int extent=tiles?64:2;
    bind_plane(pages,extent,extent,extent,1,0);
    int size=film.peak>0?FILM_SIDE:1;
    bind_plane(film.height,size,size,1,1,1);
    field_supports();
    plate_n4_digest=n4_dig;
    plate_n4_valid=1;
    ss_plate_hwm_seal();
    return &plate;
}

/* Mode 1. Same camera as ss_opt_prepare_scene. Take only the new
 * viewing coordinates. The previous admitted plate owns the dimensions
 * and the actual vessel sine, including for a stopped pour. Never read
 * a provisional grab or a different child's g_scene. */
__attribute__((visibility("default"))) OpticalCommand *ss_plate_camera(float yaw,float pitch,float zoom){
    float w=plate.lens[3], h=plate.lens[7];
    if(!(w>0 && h>0 && yaw>-1.e9f && yaw<1.e9f && pitch>-1.e9f &&
         pitch<1.e9f && zoom>0 && zoom<1.e9f))return 0;
    float d=3.15f/zoom, cp=ss_cos(pitch), ratio=w/h;
    V3 origin=v3(d*ss_sin(yaw)*cp,.48f+d*ss_sin(pitch),d*ss_cos(yaw)*cp);
    V3 forward=v3_norm(v3_sub(v3(0,.48f,0),origin));
    V3 axis=v3_norm(v3(-forward.z,0,forward.x));
    V3 centre=v3_add(origin,v3_mul(axis,framing(ratio,plate.lens[25])));
    optic_vector(0,centre,w);
    optic_vector(1,forward,h);
    optic_vector(2,axis,.55f*ratio);
    optic_vector(3,v3_cross(axis,forward),.55f);
    return &plate;
}
