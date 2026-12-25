CC ?= cc
CFLAGS ?= -O2
CSTD = -std=c11 -Wall -Wextra -Werror -ffp-contract=off
GLEAN ?= glean
ifeq ($(shell uname -s),Darwin)
GMP ?= $(shell brew --prefix gmp 2>/dev/null || echo /opt/homebrew)
CPPFLAGS += -I$(GMP)/include
LDFLAGS += -L$(GMP)/lib
endif
LDLIBS += -lgmp -lm
CORE = graph.c observe.c boundary.c tape.c qrun.c native/pbit/pbit_core.c
HEAD = qrun.h graph.h boundary.h tape.h generated/circuit.inc native/qbit/qbit.h native/pbit/pbit_core.h native/pbit/pbit_window.h
.PHONY: all check verify proof layout clean regenerate
all: qrun
layout:
	python3 check_layout.py
qrun: main.c $(CORE) $(HEAD) | layout
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) main.c $(CORE) $(LDFLAGS) $(LDLIBS) -o $@
depth: examples/depth.c $(CORE) $(HEAD) | layout
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) examples/depth.c $(CORE) $(LDFLAGS) $(LDLIBS) -o $@
distinguish: examples/distinguish.c $(CORE) $(HEAD) | layout
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) examples/distinguish.c $(CORE) $(LDFLAGS) $(LDLIBS) -o $@
check: qrun depth distinguish
	python3 journey.py ./qrun
	./depth
	./distinguish
	./distinguish 1024 511
verify: check proof
proof:
	sh verify.sh
regenerate:
	"$(GLEAN)" --law circuit.lean > generated/circuit.inc.new
	"$(GLEAN)" --seal circuit.lean > generated/seal.json.new
	python3 check_layout.py generated/seal.json.new
	mv generated/circuit.inc.new generated/circuit.inc
	mv generated/seal.json.new generated/seal.json
clean:
	rm -rf .build
	rm -f qrun depth distinguish *.o generated/*.new
