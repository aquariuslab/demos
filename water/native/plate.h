/* A single optical command issued from a committed native world. Pointers are
 * offsets into the issuing instance. All textures contain physical fields or
 * orbit data, never a rendered frame. No readback or solver in the presenter.
 * lens[76..78] = virtual origin of the dense window, lens[79] = final
 * uploaded slice, lens[80] = texture capacity in slices, lens[81..82] =
 * world height bounds for the contained surface. The descriptor
 * always carries the actual upload dimensions of the current frame. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    float lens[128];
    uint32_t count;
    struct { uint32_t ptr, width, height, depth, channels, linear; } plane[6];
} OpticalCommand;
static OpticalCommand plate;
// The presenter reads the program once at admission or context restore.
// Like an exported box, the returned bytes live until the next evaluation.
static const unsigned char program[] = {
#embed SS_PLATE_IMAGE
};
_Static_assert(sizeof g_stage>=65536,"shader expansion");
__attribute__((visibility("default"))) const unsigned char *ss_plate_source(void) {
    const unsigned char *p=program;
    unsigned char *out=(unsigned char *)(void *)&g_stage;
    unsigned n=0;
    while(*p){
        unsigned k=*p++;
        if(k<128){
            __builtin_memcpy(out+n,p,k);
            p+=k;n+=k;
        }else{
            unsigned d=p[0]+256u*p[1];p+=2;
            // A match may overlap its own continuation.
            for(unsigned j=0;j<k-125;j++,n++)out[n]=out[n-d];
        }
    }
    out[n]=0;
    return out;
}
static inline void bind_plane(const void *data, uint32_t w, uint32_t h, uint32_t d, uint32_t ch, uint32_t linear) {
    unsigned n = plate.count++;
    plate.plane[n].ptr = (uint32_t)(uintptr_t)data;
    plate.plane[n].width=w; plate.plane[n].height=h; plate.plane[n].depth=d;
    plate.plane[n].channels=ch; plate.plane[n].linear=linear;
}
#ifdef __cplusplus
}
#endif
