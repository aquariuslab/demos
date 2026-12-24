# every instrument of the cavity is one zero-import module, one lane script and one document.
#   make smoke      build site/smoke
#   make verify     the stack against its lock, the proofs, and every gate of the law on two builds and the module
#   make water beach brot fluid   the four instruments in their own folders
# it takes clang with wasm-ld, binaryen's wasm-opt, node and lean 4.35.0.
CC ?= cc
LEAN ?= lean
NODE ?= node
CFLAGS := -std=c11 -Wall -Wextra -Werror -ffp-contract=off -DCOLONY_CAVITY_SHIM -DLL_SETTLED_ONLY -Inative -Istack
CORES := stack/liquidlight_core.c stack/qbit.c stack/softpoint.c
CAVITY := native/cavity.c native/cavity_dial.c native/cavity_lens.c native/cavity_link.c
MODULE := native/cavity_shell.c native/cavity_shim.c
SMOKE := $(wildcard native/smoke_*.c)

.PHONY: all cavity smoke verify stack lean say laws graph gates water beach brot fluid test clean
all: smoke water beach brot fluid

smoke: $(CAVITY) $(MODULE) $(SMOKE) $(CORES) stack/softshell_core.c
	$(NODE) tools/build.mjs smoke

.build/%-o3: tools/meter.c $(CAVITY) $(CORES) $(wildcard native/*)
	@mkdir -p .build
	$(CC) -O3 $(CFLAGS) tools/meter.c $(CAVITY) $(wildcard native/$*_*.c) $(CORES) -lm -o $@
.build/%-o0: tools/meter.c $(CAVITY) $(CORES) $(wildcard native/*)
	@mkdir -p .build
	$(CC) -O0 $(CFLAGS) tools/meter.c $(CAVITY) $(wildcard native/$*_*.c) $(CORES) -lm -o $@

.build/%-true: tools/meter.c $(CAVITY) $(CORES) $(wildcard native/*)
	@mkdir -p .build
	$(CC) -O2 -DGLEAN_TRUE $(CFLAGS) tools/meter.c $(CAVITY) $(wildcard native/$*_*.c) $(CORES) -lm -o $@

stack:
	@awk '{print $$1"  "$$2}' stack.lock | shasum -a 256 -c -
lean:
	@for f in proofs/lean/cards/*/model.lean; do echo "$$f"; $(LEAN) -DwarningAsError=true $$f > .lean.txt || { cat .lean.txt; exit 1; }; ! grep -q sorryAx .lean.txt || exit 1; done; rm -f .lean.txt
# the laws are written in glean, in law/. what stands in native/*.inc is what glean says of them: it is printed, never edited
.build/lean/glean/speak.olean: stack/glean/step.lean stack/qbit/state.lean stack/glean/protocol.lean stack/glean/speak.lean
	@mkdir -p .build/lean/glean .build/lean/qbit
	$(LEAN) -DwarningAsError=true -R stack -o .build/lean/glean/step.olean stack/glean/step.lean
	LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true -R stack -o .build/lean/qbit/state.olean stack/qbit/state.lean
	LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true -R stack -o .build/lean/glean/protocol.olean stack/glean/protocol.lean
	LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true -R stack -o $@ stack/glean/speak.lean
# what is done is worked out from the files as they stand, and written nowhere. a node has no place to say so
graph: .build/lean/glean/speak.olean
	-@GLEAN=tools/glean python3 stack/glean/graph.py graph.json --write GRAPH.md
say: .build/lean/glean/speak.olean
	@for f in law/*.lean; do n=$$(basename $$f .lean); LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true --run $$f > .build/$$n.inc || { cat .build/$$n.inc; exit 1; }; cp .build/$$n.inc native/$$n.inc; done
laws: .build/lean/glean/speak.olean
	@for f in law/*.lean; do n=$$(basename $$f .lean); LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true --run $$f > .build/$$n.inc && cmp .build/$$n.inc native/$$n.inc || exit 1; echo "$$n loses nothing, and native/$$n.inc is what it says"; done
gates: smoke .build/smoke-o3 .build/smoke-o0 .build/smoke-true
	./.build/smoke-o3 return 10000
	./.build/smoke-true return 2000 2>&1 | tee .build/true.txt; ! grep -v " 0 of them were wrong" .build/true.txt | grep "were wrong"
	./.build/smoke-o3 entropy 1000 8000 32
	./.build/smoke-o3 dial 200000
	./.build/smoke-o3 lanes 900 1640 750
	./.build/smoke-o3 rest 642 1202 440 200
	for s in "777 610 200" "1001 701 200" "403 875 300"; do $(NODE) tools/meter.mjs smoke whole $$s || exit 1; done
	$(NODE) tools/meter.mjs smoke deal 480 900 3 240
	@for s in 1 2 3 4 5 6 7 8; do SEED=$$s $(NODE) tools/meter.mjs smoke crew 480 900 4 240 || exit 1; done
	@for s in 1 2 3 4 5 6 7 8 9 10 11 12; do ./.build/smoke-o3 visit $$s 24 .build/visit-$$s.txt || exit 1; done
	@for s in 13 14 15 16; do ./.build/smoke-o3 visit $$s 70 || exit 1; done
	$(NODE) tools/meter.mjs smoke link $$(ls .build/visit-*.txt)
	@a=$$(./.build/smoke-o3 digest 1200); b=$$(./.build/smoke-o0 digest 1200); c=$$($(NODE) tools/meter.mjs smoke digest 1200 | sed 's/ faults 0//'); echo "$$a"; [ "$$a" = "$$b" ] && [ "$$a" = "$$c" ] && echo "-O3, -O0 and the module stand on one digest"
verify: stack lean laws gates

water:
	cd water && npm ci --ignore-scripts --no-audit --no-fund && npm run build
beach:
	cd beach && npm ci --ignore-scripts --no-audit --no-fund && npm run build
brot:
	cd brot && npm ci --ignore-scripts --no-audit --no-fund && npm run build
fluid:
	cd fluid && python3 build.py --prebuilt
test: verify
	cd fluid && python3 build.py --prebuilt
clean:
	rm -rf .build
