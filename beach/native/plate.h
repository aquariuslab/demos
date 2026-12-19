/* A single optical command issued from a committed native world. Pointers are
 * offsets into the issuing instance. All textures contain physical fields or
 * orbit data, never a rendered frame. No readback or solver in the presenter. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    float lens[128];
    uint32_t count;
    struct { uint32_t ptr, width, height, depth, channels, linear; } plane[4];
    // 112 extra contact roots, two masks, 16 bounds and 16 extra optical ripples.
    // The original 612-byte prefix is still the entire short command.
    float extra[146*4];
} OpticalCommand;
static_assert(__builtin_offsetof(OpticalCommand,extra)==612);
static OpticalCommand plate;
static const unsigned char program[] = {
#embed "plate.frag"
,
#embed "drop.inc"
,
#embed "cast.inc"
,0};
__attribute__((visibility("default"))) const unsigned char *ss_plate_source(void) { return program; }
static inline void bind_plane(const float *data, uint32_t w, uint32_t h, uint32_t d, uint32_t ch, uint32_t linear) {
    unsigned n = plate.count++;
    plate.plane[n].ptr = (uint32_t)(uintptr_t)data;
    plate.plane[n].width=w; plate.plane[n].height=h; plate.plane[n].depth=d;
    plate.plane[n].channels=ch; plate.plane[n].linear=linear;
}
#ifdef __cplusplus
}
#endif
