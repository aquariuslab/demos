#!/bin/sh
set -eu
mkdir -p .build/qbit
export LEAN_PATH="$PWD/.build${LEAN_PATH:+:$LEAN_PATH}"
lean -DwarningAsError=true -R proofs -o .build/qbit/state.olean proofs/qbit/state.lean
for name in universal nest butterfly; do
    lean -DwarningAsError=true "proofs/$name.lean" > ".build/$name.txt" || { cat ".build/$name.txt"; exit 1; }
    cat ".build/$name.txt"
    if grep -q 'sorryAx' ".build/$name.txt"; then exit 1; fi
done
grep -q "Universal.nested_program" .build/universal.txt
