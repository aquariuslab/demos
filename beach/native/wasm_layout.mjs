// Compile the browser layout, including the three time coordinates of the surf.
// The CPU reference, parity executable and on-disk .cu stay interleaved.
// The scalar and browser builds use the same contact law before layout.
import {readFileSync} from 'node:fs'
import {createHash} from 'node:crypto'
import assert from 'node:assert/strict'

let src = readFileSync(new URL('./beach_realm_1e18_sm86.cu', import.meta.url), 'utf8')
assert.equal(createHash('sha256').update(src).digest('hex'),
  '6c673a1a6908b414b9320e453bf31a051efd8b836e4c9e8dac5eb72801aad239',
  'Check the memory layout against the new reference before building')
function replaceOnce(before, after) {
  assert.equal(src.split(before).length, 2, before)
  src = src.replace(before, after)
}
function accessors(signature, pattern, count, index) {
  const start = src.indexOf(signature)
  const end = src.indexOf('\n}', start)
  assert.ok(start >= 0 && end > start)
  const fn = src.slice(start, end)
  assert.equal([...fn.matchAll(pattern)].length, count, signature)
  src = src.slice(0, start) + fn.replace(pattern, index) + src.slice(end)
}

// The reference describes a sun above the horizon. Carry the signed
// solar direction through the browser lens and its scalar fallback.
replaceOnce(`                    e0 * (2.15f * 0.2648f * m_r * p_r + mie) * ts.z * gs.z);
    return sky;`,
`                    e0 * (2.15f * 0.2648f * m_r * p_r + mie) * ts.z * gs.z);
    if(fc->sun_dir.y<.01f) {
        const float night = 1.f-br_smoothstep(-.21f,.01f,fc->sun_dir.y);
        sky = v3_add(sky,v3_mul(v3(.003f,.008f,.022f),night*(.12f+.88f*expf(-mu*5.f))));
    }
    return sky;`)
replaceOnce(`        float le = hrest / (fc->sun_dir.y + 0.12f), lcap = 0.8f + 2.2f * fc->cloud_deck;`,
`        float le = hrest / (br_clamp(fc->sun_dir.y,0.f,1.f) + 0.12f), lcap = 0.8f + 2.2f * fc->cloud_deck;`)
replaceOnce(`    float se = br_clamp(ws->sun_elev, 0.02f, 1.55f);`,
`    /* Keep the signed direction through the horizon. Only the air
     * column and incoming beam are restricted to the upper hemisphere. */
    float se = ws->sun_elev;`)
replaceOnce(`    fc->sun_tau = br_atmo_tau(fc->sun_dir.y, &m_r, &m_m);
    fc->sun_col = v3_mul(v3_exp(v3_mul(fc->sun_tau, -1.0f)), BR_SUN_K);`,
`    fc->sun_tau = br_atmo_tau(br_clamp(fc->sun_dir.y, 0.f, 1.f), &m_r, &m_m);
    fc->sun_col = v3_mul(v3_exp(v3_mul(fc->sun_tau, -1.0f)),
                        BR_SUN_K * br_smoothstep(-0.00465f, 0.00465f, se));`)
replaceOnce(`    fc->amb_col = v3_mix(amb_gnd, amb_cov, br_sat(0.40f + 0.65f * cc));
    /* Sunlight refracted into still water (Snell, n = 1.333) and its Fresnel transmission. */`,
`    fc->amb_col = v3_mix(amb_gnd, amb_cov, br_sat(0.40f + 0.65f * cc));
    // Diffuse sky after sunset, independent of the submerged sun.
    const float night = 1.f-br_smoothstep(-.21f,.01f,se);
    fc->amb_col = v3_add(fc->amb_col,v3_mul(v3(.009f,.018f,.038f),night));
    /* Sunlight refracted into still water (Snell, n = 1.333) and its Fresnel transmission. */`)
replaceOnce(`    float ci = fc->sun_dir.y;`,
`    float ci = br_clamp(fc->sun_dir.y,0.f,1.f);`)
replaceOnce(`    float sdist = 1.0f / (fc->sun_dir.y + k);`,
`    float sdist = 1.0f / (br_clamp(fc->sun_dir.y,0.f,1.f) + k);`)

// Share the physical face law between the scalar reference and Wasm.
// The pinned CUDA file stays byte-identical. Keep replacements checked.
const faceStart=src.indexOf('static BR_HD int32_t br_lat_face_depth(')
const faceEnd=src.indexOf('\n}',faceStart)+2
assert.ok(faceStart>0 && faceEnd>faceStart)
replaceOnce(src.slice(faceStart,faceEnd),'#include "strand.h"')
replaceOnce('    int32_t D = ((sa > sb) ? sa : sb) - ((L->b[a] > L->b[b]) ? L->b[a] : L->b[b]);',
            '    int32_t D=ss_mobile(L,a,b,sa>sb?sa:sb);')
replaceOnce('if (D <= 420) { *f_out = 0; *t_out = 0; return; }',
            'if (D <= 420) { *f_out=*t_out=L->dissip?0:f; return; }')
replaceOnce('return (uint32_t)(int32_t)((((ds * (int64_t)D) >> 22) * (int64_t)4465) >> 16);',
            'const uint32_t k=(uint32_t)(((((ds<0?-ds:ds)*(int64_t)D)>>22)*4465)>>16); return ds<0?0u-k:k;')
replaceOnce('return (int32_t)(((int64_t)t * (int64_t)((t > 0) ? L->s[a] : L->s[b])) >> 15);',
            'return t>0?(int32_t)(((int64_t)t*L->s[a])>>15):(int32_t)(-(((-(int64_t)t)*L->s[b])>>15));')
for(const adj of ['i - 1','i + 1','i - BR_LAT_NX','i + BR_LAT_NX']){
  replaceOnce('L->b['+adj+'] + L->w['+adj+'] : c;',
              'ss_neighbour(L,'+adj+',c) : c;')
}
const startBed='static void br_lat_init(BrLattice *H, const BrWorldState *ws, float t, int warm) {'
replaceOnce(startBed,startBed+'\n    ss_rise_bound=0x7fffffff;')
// The immutable arrival retains its original sixteen-entry format.
// A live visit has room for 128 independently washed contacts and 64 ripples.
replaceOnce('#define BR_MAX_FOOTPRINTS   16u','#define BR_MAX_FOOTPRINTS   128u')
replaceOnce('#define BR_MAX_RIPPLES      12u','#define BR_MAX_RIPPLES      64u')
replaceOnce(
  'static BrFpKeep br_h_fpk = { { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f } };',
  'static BrFpKeep br_h_fpk = { { ' + Array(128).fill('1.0f').join(', ') + ' } };'
)
// Keep the original stamp law and signed construction in both targets.
// A mound inserted between two footsteps cannot steer or flip either foot.
const header='static BR_HD float br_footprints_dh('
replaceOnce(header,'#define uint uint32_t\n#include "drop.inc"\n#undef uint\n'+header)
replaceOnce('        near_fp = 1;',`        near_fp = 1;
        if (ws->footprints[i].depth < 0.0f) {
            dh -= ws->footprints[i].depth * br_fp_keep(i) * ss_drop(dx,dz,R,fx,fz);
            continue;
        }
        uint32_t prev=0u, walk=0u;
        for (uint32_t j=0;j<i;j++) if(ws->footprints[j].depth>=0.0f){prev=j;walk++;}
        uint32_t next=i+1u;
        while(next<ws->n_footprints && next<BR_MAX_FOOTPRINTS && ws->footprints[next].depth<0.0f)next++;`)
replaceOnce('if (i > 0u) {\n            float ex = fx - ws->footprints[i - 1u].x, ez = fz - ws->footprints[i - 1u].z;',
            'if (walk > 0u) {\n            float ex = fx - ws->footprints[prev].x, ez = fz - ws->footprints[prev].z;')
replaceOnce('if (!found && i + 1u < ws->n_footprints && i + 1u < BR_MAX_FOOTPRINTS) {\n            float ex = ws->footprints[i + 1u].x - fx, ez = ws->footprints[i + 1u].z - fz;',
            'if (!found && next < ws->n_footprints && next < BR_MAX_FOOTPRINTS) {\n            float ex = ws->footprints[next].x - fx, ez = ws->footprints[next].z - fz;')
replaceOnce('float side = (i & 1u) ? 1.0f : -1.0f;', 'float side = (walk & 1u) ? 1.0f : -1.0f;')
const ray='static BR_HD void br_cast_ray('
replaceOnce(ray,'#define SS_CAST_NATIVE\n#include "cast.inc"\n#undef SS_CAST_NATIVE\n'+ray)
replaceOnce('    *t_hit_out = t_hit;',`    if (t_hit>0.0f) {
        float t=ss_sculpt(ro,rd,t_hit,ws);
        if(t<t_hit){
            float sh,wh;
            br_surface_h(ro.x+rd.x*t,ro.z+rd.z*t,ws,&sh,&wh);
            if(wh<=sh+0.004f){ t_hit=t; hit_kind=1; }
        }
    }
    *t_hit_out = t_hit;`)
const wash='static void br_fp_wash('
replaceOnce(wash,'#include "drop_bed.h"\n'+wash)
replaceOnce('        for (uint32_t j = 0u; j < br_fp_n_seen; j++)',`        // Each co-located layer keeps its own age after the next one lands.
        uint32_t skip=0;
        if(f->depth<0.f)for(uint32_t k=0;k<i;k++){
            const BrFootprint *p=ws->footprints+k;
            if(p->x==f->x && p->z==f->z && p->radius==f->radius && p->depth==f->depth)skip++;
        }
        for (uint32_t j = 0u; j < br_fp_n_seen; j++)`)
replaceOnce('br_fp_seen[j].depth == f->depth) { keep[i] = br_fp_seen_keep[j]; break; }',
            'br_fp_seen[j].depth == f->depth) { if(skip){skip--;continue;} keep[i] = br_fp_seen_keep[j]; break; }')
replaceOnce('            if (water > 0.01f) {\n                keep[i] *= expf(-(float)steps * (1.0f / BR_LAT_RATE) * (1.0f / 1.1f) * br_sat(water * 30.0f));',`            float exposure=f->depth<0.f?ss_drop_bed(&H->p,f).water(H,f):(water>0.01f?br_sat(water*30.f):0.f);
            if (exposure > 0.f) {
                keep[i] *= expf(-(float)steps * (1.0f / BR_LAT_RATE) * (1.0f / 1.1f) * exposure);`)
// Evaluate a single selected footprint with all of its original
// neighbours available for heading and parity. Other prints have
// zero weight in this integral and cannot change its rounded relief.
const fp=src.indexOf('static BR_HD float br_footprints_dh(')
const fpEnd=src.indexOf('\n}',fp)+2
assert.ok(fp>0&&fpEnd>fp)
const displace=src.slice(fp,fpEnd)
const selected=displace.replace('br_footprints_dh(','ss_stamp_dh(uint32_t selected, float retention, ')
  .replaceAll('br_fp_keep(i)','retention')
  .replace('for (uint32_t i = 0u; i < ws->n_footprints && i < BR_MAX_FOOTPRINTS; i++) {','for (uint32_t i=selected;i==selected;i++) {')
assert.ok(selected.includes('i=selected'))
src=src.slice(0,fpEnd)+'\n'+selected+src.slice(fpEnd)
if(process.argv[2]==='--scalar'){
  process.stdout.write(src);
  process.exitCode=0
}else{
// Derive the band traversal directly from the pinned scalar contact law.
// Only substitute the depth and velocity reads which share a frozen
// pre-kick state. The scalar path remains the independent reference.
const face=src.indexOf('static BR_HD void br_lat_pair(')
const end=src.indexOf('\n}',face)+2
assert.ok(face>0&&end>face)
let pair=src.slice(face,end)
const change=(from,to)=>{
  assert.equal(pair.split(from).length,2,from)
  pair=pair.replace(from,to)
}
change('static BR_HD void br_lat_pair(', 'template<int dir> static inline __attribute__((always_inline)) void ss_strip_pair(')
change('int dir, int32_t *f_out,', 'const SsStrip &south,const SsStrip &row,const SsStrip &north,int32_t *f_out,')
change('ss_mobile(L,a,b,sa>sb?sa:sb)','row.d[x]')
for(const [args,h,v] of [
  ['a - sa_, a, fa[i - sa_]','row.@(x-1','south.@(x'],
  ['b, b + sa_, fa[i + sa_]','row.@(x+1','north.@(x'],
  ['a - sc_, b - sc_, fa[i - sc_]','south.@(x','row.@(x-1'],
  ['a + sc_, b + sc_, fa[i + sc_]','north.@(x','row.@(x+1']
]){
  for(const fn of ['vel','visc']){
    const tail=fn==='visc'?', Df, uv)':')'
    change('br_lat_'+fn+'(L, '+args+tail,
       '(dir?'+v.replace('@',fn)+tail+':'+h.replace('@',fn)+tail+')')
  }
}
src=src.slice(0,end)+'\n#include "strip.h"\n'+pair+src.slice(end)

replaceOnce('#define BR_LAT_CF ', '#include "record_layout.h"\n#define BR_LAT_CF ')
replaceOnce('const float *row = lv->f + BR_LAT_REC * ', 'const int row = ')
replaceOnce('const float *c = row + BR_LAT_REC * i;', 'const int cell = row + i;')
accessors('static BR_HD void br_lat_sample(', /\bc\[([0-6])\]/g, 9, 'lv->f[br_rec_offset(cell,$1)]')

replaceOnce('const float *c = lv->f + BR_LAT_REC * (iv * BR_LAT_NX + iu) + 7;',
            'const int cell = iv * BR_LAT_NX + iu;')
const neighbors = new Map([
  ['0', 'cell'], ['BR_LAT_REC', 'cell+1'],
  ['BR_LAT_REC * BR_LAT_NX', 'cell+BR_LAT_NX'],
  ['BR_LAT_REC * BR_LAT_NX + BR_LAT_REC', 'cell+BR_LAT_NX+1']
])
accessors('static BR_HD float br_lat_curv(', /\bc\[([^\]]+)\]/g, 6, (_, offset) => {
  assert.ok(neighbors.has(offset))
  return 'lv->f[br_rec_offset(' + neighbors.get(offset) + ',7)]'
})

replaceOnce('    float *r = L->rec + BR_LAT_REC * i;\n', '')
accessors('static BR_HD void br_lat_cell_rec(', /\br\[([0-7])\]/g, 8, 'L->rec[br_rec_offset(i,$1)]')
// The inactive producer record is the third orientation of the fields
// which would otherwise be overwritten. The native source stays pinned.
// A drift still uses exactly the same limited flux and soaking law. Expose
// that integer before addition and give the wet result its own destination.
replaceOnce('    float    rec[BR_LAT_REC * BR_LAT_CELLS];', `    union {
        float rec[BR_LAT_REC * BR_LAT_CELLS];
        struct {
            int32_t fx[BR_LAT_CELLS], fz[BR_LAT_CELLS];
            float foam[BR_LAT_CELLS], wet[2][BR_LAT_CELLS], vor[2][BR_LAT_CELLS];
            uint16_t s[2][BR_LAT_CELLS];
        } time;
    };`)
replaceOnce('br_lat_cell_c(const BrLatP *L, int x, int z, int fwd) {',
            'br_lat_cell_c(const BrLatP *L, int x, int z, int fwd, uint32_t *exchange=nullptr, float *wet=nullptr) {')
replaceOnce('    uint32_t d = br_lat_net(L, x, z);',
            '    uint32_t d = br_lat_net(L, x, z);\n    if (exchange) exchange[i]=d;')
replaceOnce('        L->wet[i] = wt;', '        (wet?wet:L->wet)[i] = wt;')
replaceOnce('br_lat_cell_rec(const BrLatP *L, int x, int z) {',
            'br_lat_cell_rec(const BrLatP *L, int x, int z, const uint32_t *exchange=nullptr) {')
replaceOnce('(float)(int32_t)br_lat_net(L, x, z) * (BR_LAT_RATE / BR_LAT_Q)',
            '(float)(int32_t)(exchange?exchange[i]:br_lat_net(L, x, z)) * (BR_LAT_RATE / BR_LAT_Q)')
// A splash changes the depth after the drift, never the observed rate.
replaceOnce('static void br_lat_splash(', 'static inline void ss_force(int, uint32_t);\nstatic void br_lat_splash(')
const apply = 'H->w[i] = (int32_t)((uint32_t)H->w[i] + (uint32_t)(int32_t)((int64_t)v - c));'
replaceOnce(apply, 'ss_force(i,(uint32_t)(int32_t)((int64_t)v - c));\n                '+apply)
// The native reference keeps its own scalar traversal. Group adjacent
// roller targets here, inside the existing browser record adapter.
replaceOnce('int z, const uint32_t *exchange=nullptr) {',
            'int z, const uint32_t *exchange=nullptr, ShoreRoll *group=nullptr) {')
replaceOnce('            float sum = 0.0f, fsum = 0.0f, wsum = 0.0f;', `
            float sum = 0.0f, fsum = 0.0f, wsum = 0.0f;
            if(group && x+3 < BR_LAT_NX-R) {
                group->read<R>(L,i,sum,fsum);
                wsum=(float)((R+1)*(R+1)*(R+1)*(R+1));
            } else {`)
replaceOnce('            float kr = br_smoothstep(0.0f, 0.045f, fsum / wsum)',
            '            }\n            float kr = br_smoothstep(0.0f, 0.045f, fsum / wsum)')
process.stdout.write(src)
}
