CLANG := /opt/homebrew/opt/llvm/bin/clang
CLANGXX := /opt/homebrew/opt/llvm/bin/clang++
WASMLD := /opt/homebrew/bin/wasm-ld

CU_SRC := beach_realm_1e18_sm86.cu
WASM_SRC := softspace_beach_wasm.cpp
SHIM_HDRS := wasm_shim/br_math.h wasm_shim/math.h wasm_shim/stdint.h wasm_shim/string.h wasm_shim/stdlib.h wasm_shim/stdio.h wasm_shim/time.h

WASM_OBJ := softspace_beach.o
WASM_OUT := ../public/space/softspace_beach.wasm
SHARED_OUT := ../public/space/softspace_beach_shared.wasm
EMU_BIN := beach_realm_1e18_emu
PARITY_BIN := softspace_beach_selftest

WASM_CXXFLAGS := --target=wasm32 -x c++ -std=c++17 -DBEACH_REALM_CPU_EMU -O3 -msimd128 -mbulk-memory -matomics -fno-builtin -nostdlib -nostdinc -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffp-contract=off -Wall -Wextra -Werror -Wno-c23-extensions -Iwasm_shim
WASM_LDFLAGS := --no-entry --export-dynamic --gc-sections --initial-memory=29360128 --max-memory=268435456

EMU_CXXFLAGS := -O3 -std=c++17 -x c++ -DBEACH_REALM_CPU_EMU -Wall -Wextra -Werror
PARITY_CXXFLAGS := -O3 -std=c++17 -DBEACH_REALM_CPU_EMU -DSOFTSPACE_BEACH_NATIVE_SELFTEST -ffp-contract=off -Wall -Wextra -Werror

.PHONY: all emu wasm selftest parity clean

all: emu wasm parity

emu: $(EMU_BIN)
	BEACH_REALM_SEED=0 ./$(EMU_BIN)

$(EMU_BIN): $(CU_SRC)
	$(CLANGXX) $(EMU_CXXFLAGS) $(CU_SRC) -lm -o $(EMU_BIN)

wasm: $(WASM_OUT) $(SHARED_OUT)

$(WASM_OBJ): $(WASM_SRC) $(CU_SRC) $(SHIM_HDRS) hot.h return.h shore.h tide.h plate.h aperture.h plate.frag drop.inc cast.inc drop_bed.h record_layout.h strand.h strip.h impulse.h wasm_layout.mjs
	@set -e; dir=$$(mktemp -d); trap 'rm -f "$$dir/browser_records.inc"; rmdir "$$dir"' EXIT; \
	node wasm_layout.mjs > "$$dir/browser_records.inc"; \
	$(CLANG) $(WASM_CXXFLAGS) -I. -I"$$dir" -c $(WASM_SRC) -o $(WASM_OBJ)

vessel.o: softspace_vessel12_wasm.c machine.h
	$(CLANG) --target=wasm32 -std=c11 -DSS_BEACH -ffp-contract=off -O3 -msimd128 -mbulk-memory -matomics -fno-builtin -nostdlib -Wall -Wextra -Werror -c $< -o $@

coast.pic.o: $(WASM_OBJ)
	@set -e; dir=$$(mktemp -d); trap 'rm -f "$$dir/browser_records.inc"; rmdir "$$dir"' EXIT; \
	node wasm_layout.mjs > "$$dir/browser_records.inc"; \
	$(CLANG) $(WASM_CXXFLAGS) -Os -flto -I. -I"$$dir" -fPIC -c $(WASM_SRC) -o $@

vessel.pic.o: softspace_vessel12_wasm.c machine.h
	$(CLANG) --target=wasm32 -std=c11 -DSS_BEACH -ffp-contract=off -Os -flto -msimd128 -mbulk-memory -matomics -fno-builtin -nostdlib -Wall -Wextra -Werror -fPIC -c $< -o $@

$(SHARED_OUT): coast.pic.o vessel.pic.o check_region.mjs ../src/engine/shoreLink.js Makefile
	mkdir -p ../public/space
	$(WASMLD) $(WASM_LDFLAGS) --strip-all --compress-relocations --shared-memory --pie --import-memory --export-memory --allow-undefined-file=heap.symbols -o $@ coast.pic.o vessel.pic.o
	node check_region.mjs $@

$(WASM_OUT): $(WASM_OBJ) vessel.o
	mkdir -p ../public/space
	$(WASMLD) $(WASM_LDFLAGS) -o $(WASM_OUT) $(WASM_OBJ) vessel.o
	node -e 'const fs=require("fs");const b=fs.readFileSync("$(WASM_OUT)");if(!WebAssembly.validate(b))throw new Error("WASM validate failed");const m=new WebAssembly.Module(b);const imps=WebAssembly.Module.imports(m);const exps=WebAssembly.Module.exports(m);if(imps.length!==0)throw new Error("Non-zero imports: "+JSON.stringify(imps));console.log("WASM OK:",b.length,"bytes, 0 imports,",exps.length,"exports");'

$(PARITY_BIN): ../tests/deposit.h $(WASM_SRC) $(CU_SRC) $(SHIM_HDRS) hot.h shore.h tide.h drop.inc cast.inc drop_bed.h record_layout.h strand.h strip.h impulse.h wasm_layout.mjs
	@set -e; dir=$$(mktemp -d); trap 'rm -f "$$dir/browser_records.inc"; rmdir "$$dir"' EXIT; \
	node wasm_layout.mjs --scalar > "$$dir/browser_records.inc"; \
	$(CLANGXX) $(PARITY_CXXFLAGS) -I. -I"$$dir" $(WASM_SRC) -lm -o $(PARITY_BIN)

selftest: $(PARITY_BIN)
	./$(PARITY_BIN)

parity: $(WASM_OUT) $(PARITY_BIN)
	@set -e; \
	NAT=$$(./$(PARITY_BIN)); \
	echo "NATIVE: $$NAT"; \
	WASM=$$(node -e 'const fs=require("fs");const b=fs.readFileSync("$(WASM_OUT)");const m=new WebAssembly.Module(b);const inst=new WebAssembly.Instance(m,{});const e=inst.exports;const ok=e.ss_beach_parity_selftest();const ptr=e.ss_beach_selftest_out_ptr();const dv=new DataView(e.memory.buffer,ptr,72);const u32=(o)=>dv.getUint32(o,true);const i32=(o)=>dv.getInt32(o,true);const hex64=(lo,hi)=>((BigInt(hi)<<32n)|BigInt(lo)).toString(16).padStart(16,"0");const pchk=(BigInt(u32(32))<<32n)|BigInt(u32(28));const cvol=(BigInt(i32(12))<<32n)|BigInt(u32(8));const pdig=hex64(u32(44),u32(48));const ldig=hex64(u32(52),u32(56));const fperr=dv.getFloat64(64,true);console.log(`SOFTSPACE_BEACH_PARITY_PASS=$${ok} probes=$${u32(20)}/$${u32(24)} chk=$${pchk} geo=$${u32(36)} band_parity=$${u32(40)} contact_rev=$${u32(4)} contact_vol=$${cvol} contact_rewind=$${u32(16)} fp_vol_err=$${fperr.toExponential(2)} pixel_digest=$${pdig} lattice_digest=$${ldig} slab_bytes=$${e.ss_beach_working_slab_bytes()} particle_array_bytes=$${u32(60)}`);if(!ok)process.exit(1);'); \
	echo "WASM:   $$WASM"; \
	if [ "$$NAT" != "$$WASM" ]; then echo "PARITY MISMATCH!"; exit 1; fi; \
	echo "BIT-EXACT WASM == NATIVE PARITY VERIFIED!"

clean:
	rm -f $(WASM_OBJ) vessel.o vessel.pic.o coast.pic.o $(EMU_BIN) $(PARITY_BIN)
