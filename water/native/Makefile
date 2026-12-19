# Page 0 holds the parent. Pages 1 through 27 hold its immutable programs and tide.
SITE_END := 1835008
# Reserve at least one 16-byte material input per lane in the standalone ABI.
# Do not depend on accidental page padding at the end of the image.
FIRST_MARKS := 65536
# Optics and vessel source taken from aquariuslab/computer 3a0f01d063eda3adc94c593dfb8177f06917e496
WASM_CC ?= /opt/homebrew/opt/llvm/bin/clang
FLAGS := --target=wasm32 -std=c23 -O3 -ffp-contract=off -Wall -Wextra -Werror -msimd128 -mbulk-memory -nostdlib -fno-builtin -Wl,--no-entry -Wl,--strip-all,--compress-relocations
OPTICS := ss_opt_uniforms_ptr ss_opt_entities_ptr ss_opt_lattice_ptr ss_opt_harmonics_ptr ss_opt_rgba_ptr ss_opt_splat_ptr ss_opt_load_splat ss_opt_prepare_scene ss_opt_active_rect ss_opt_render_rows ss_opt_band_void ss_opt_probe
OUT := ../public/space
.PHONY: all
all: $(OUT)/softspace_optics.wasm $(OUT)/softspace_vessel12.wasm $(OUT)/observer.wasm
$(OUT)/softspace_optics.wasm: softspace_optics_wasm.c evaluation.h film.h ../include/softspace_optics_wasm.h
	$(WASM_CC) $(FLAGS) $(foreach sym,$(OPTICS),-Wl,--export=$(sym)) $< -o $@
$(OUT)/softspace_vessel12.wasm: softspace_water_sim.c softspace_vessel12_wasm.c glass_grip.c softspace_rods.c film.c film.h evaluation.h softspace_optics_wasm.c plate.h beam.h exposure.h material.h material_direct.h contact_band.h pbit/pbit_core.c sheet.h isovolume.h pool_light.h plate_image.mjs plate.frag pressure.h softerspace_water_cavity.h shard_tree.h circulation.h projection.h slosh.h fracture.h prism.h glass_section.h cracks.h flaws.h table.h flight.h fracture_energy.h shard_contact.h bond.h crystal.h cleavage.h rigid.h machine.h live.h visit.h journal.h paths.h lattice.h seam.h ../include/softspace_optics_wasm.h Makefile
	@set -e; image=$$(mktemp "$${TMPDIR:-/tmp}/aq-plate.XXXXXXXX"); trap 'rm -f "$$image"' EXIT; \
	node plate_image.mjs "$$image"; \
	$(WASM_CC) $(FLAGS) -DSS_PLATE_IMAGE='"'"$$image"'"' -Wl,--no-stack-first,--initial-heap=$(FIRST_MARKS),--global-base=$(SITE_END) -flto -DSS_WATER -fvisibility=hidden -Wl,--export-dynamic -Wl,--export=ss_opt_uniforms_ptr -Wl,--export=ss_grab -Wl,--export=ss_drag $(wordlist 1,5,$^) -o $@

# The assembled site lends the same reader to all three worlds. Export
# only the input to the lens, its initialization and the optical integral.
READER := ss_v12_lens_ptr ss_v12_init ss_v12_observe ss_v12_render_band
$(OUT)/observer.wasm: softspace_vessel12_wasm.c machine.h Makefile
	$(WASM_CC) $(FLAGS) -Os -fPIC -matomics -fvisibility=hidden -DSS_SITE_READER -Wl,--pie,--import-memory,--shared-memory,--max-memory=268435456,--allow-undefined $(foreach sym,$(READER),-Wl,--export=$(sym)) $< -o $@

.PHONY: test-material
test-material: material_direct.h pbit/pbit_core.c ../tests/material_direct.c
	@set -e; check=$$(mktemp "$${TMPDIR:-/tmp}/aq-material.XXXXXXXX"); trap 'rm -f "$$check"' EXIT; \
	$(CC) -O3 -std=c11 -Wall -Wextra -Werror -ffp-contract=off ../tests/material_direct.c -o "$$check"; \
	"$$check"
