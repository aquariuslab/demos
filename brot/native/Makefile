# Page 0 holds the parent. Pages 1 through 27 hold its immutable programs and tide.
SITE_END := 1835008
CLANG := /opt/homebrew/opt/llvm/bin/clang
WASMLD := /opt/homebrew/bin/wasm-ld
WASM_OUT := ../public/space/softspace_brot.wasm
OBJ := softspace_brot.o
SELFTEST := softspace_brot_selftest

WASM_CFLAGS := --target=wasm32 -O3 -std=c23 -msimd128 -mbulk-memory -fno-builtin -nostdlib -ffp-contract=off -Wall -Wextra -Werror
WASM_LDFLAGS := --strip-all --compress-relocations --no-entry --export=__stack_pointer --no-stack-first --global-base=$(SITE_END) --export-dynamic --initial-memory=8388608 --max-memory=268435456
HOST_CFLAGS := -O3 -std=c11 -ffp-contract=off -Wall -Wextra -Werror -DSOFTSPACE_BROT_SELFTEST

.PHONY: all wasm selftest clean

all: wasm selftest

wasm: $(WASM_OUT)

$(OBJ): softspace_brot.c softspace_brot.h plate.h plate.frag aim.h
	$(CLANG) $(WASM_CFLAGS) -c softspace_brot.c -o $(OBJ)

vessel.o: softspace_vessel12_wasm.c machine.h brot_visit.h
	$(CLANG) $(WASM_CFLAGS) -DSS_BROT -c $< -o $@

$(WASM_OUT): $(OBJ) vessel.o Makefile
	mkdir -p ../public/space
	$(WASMLD) $(WASM_LDFLAGS) -o $(WASM_OUT) $(OBJ) vessel.o
	node -e 'const fs=require("fs");const b=fs.readFileSync("$(WASM_OUT)");if(!WebAssembly.validate(b))throw new Error("WASM validate failed");const m=new WebAssembly.Module(b);const imps=WebAssembly.Module.imports(m);const exps=WebAssembly.Module.exports(m);if(imps.length!==0)throw new Error("Non-zero imports: "+JSON.stringify(imps));console.log("WASM OK:",b.length,"bytes, 0 imports,",exps.length,"exports");'

selftest: softspace_brot.c softspace_brot.h
	$(CLANG) $(HOST_CFLAGS) softspace_brot.c -lm -o $(SELFTEST)
	./$(SELFTEST)

clean:
	rm -f $(OBJ) $(SELFTEST) vessel.o
