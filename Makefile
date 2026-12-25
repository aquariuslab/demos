# six instruments, one boundary. what stands is worked out by the graph and written nowhere else.
#   make graph          take every gate of graph.json and print GRAPH.md
#   make lean           glean and the stack's proofs, checked by lean 4.35.0
#   make stack          every file of stack/ against the commit its lock names
#   make stack.journey  qbit's own runner, built from the locked files, out and back through one page
# it takes a c11 compiler, gmp, python 3, node, clang with wasm-ld and lean 4.35.0.
CC ?= cc
LEAN ?= lean
ifeq ($(shell uname -s),Darwin)
GMP ?= $(shell brew --prefix gmp 2>/dev/null || echo /opt/homebrew)
GMP_CFLAGS ?= -I$(GMP)/include
GMP_LIBS ?= -L$(GMP)/lib -lgmp
endif
GMP_CFLAGS ?=
GMP_LIBS ?= -lgmp
CSTD := -std=c11 -Wall -Wextra -Werror -ffp-contract=off
Q := stack/qbit/nested
SPEAK := .build/lean/glean/speak.olean
.PHONY: graph lean stack stack.journey clean

# glean is built from the files the lock names. a law is written in law/, and what stands in native/*.inc is what glean prints of it
$(SPEAK): stack/glean/step.lean stack/qbit/state.lean stack/glean/protocol.lean stack/glean/speak.lean
	@mkdir -p .build/lean/glean .build/lean/qbit
	$(LEAN) -DwarningAsError=true -R stack -o .build/lean/glean/step.olean stack/glean/step.lean > .build/lean/step.txt
	LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true -R stack -o .build/lean/qbit/state.olean stack/qbit/state.lean > .build/lean/state.txt
	LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true -R stack -o .build/lean/glean/protocol.olean stack/glean/protocol.lean > .build/lean/protocol.txt
	LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true -R stack -o $@ stack/glean/speak.lean > .build/lean/speak.txt
lean: $(SPEAK)
	@for f in $(Q)/proofs/universal.lean $(Q)/proofs/nest.lean $(Q)/proofs/butterfly.lean stack/pbit/pbit_window.lean; do \
	  LEAN_PATH=.build/lean $(LEAN) -DwarningAsError=true $$f > .build/lean.txt || { cat .build/lean.txt; exit 1; }; ! grep -q sorryAx .build/lean.txt || exit 1; done
	@echo "lean: glean, qbit's program and nest, and pbit's window stand"

# what is done is worked out from the files as they stand. a node has no place to say so
graph: $(SPEAK)
	-@GLEAN=tools/glean python3 stack/glean/graph.py graph.json --write GRAPH.md

stack:
	@awk '{print $$1"  "$$2}' stack.lock | { if command -v shasum > /dev/null; then shasum -a 256 -c - ; else sha256sum -c - ; fi; } > .build/stack.txt 2>&1 || { grep -v ': OK$$' .build/stack.txt; exit 1; }
	@echo "stack: $$(wc -l < stack.lock | tr -d ' ') files, each the one its lock names"

stack.journey:
	@mkdir -p .build
	@$(CC) $(GMP_CFLAGS) $(CSTD) -O2 $(Q)/main.c $(Q)/graph.c $(Q)/observe.c $(Q)/boundary.c $(Q)/tape.c $(Q)/qrun.c $(Q)/native/pbit/pbit_core.c $(GMP_LIBS) -lm -o .build/qrun
	@python3 $(Q)/journey.py .build/qrun > .build/journey.txt || { cat .build/journey.txt; exit 1; }
	@echo "stack: $$(grep -c 'returned$$' .build/journey.txt) programs out and back through one page of 4096 bytes and one bank of 237600, each returned"

clean:
	rm -rf .build
