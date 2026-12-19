#!/bin/bash
set -eu
cd "$(dirname "$0")"
CC=${CC:-clang}
flags=(--target=wasm32-unknown-unknown -O3 -std=c11 -fwrapv -ffreestanding -nostdlib -fvisibility=hidden -fno-math-errno -matomics -mbulk-memory -msimd128 -mnontrapping-fptoint -ffp-contract=off -Wno-unknown-pragmas)
link=(-Wl,--import-memory,--shared-memory,--initial-memory=50331648,--max-memory=268435456,--no-stack-first,--global-base=1835008,-z,stack-size=262144,--no-entry,--strip-all,--export-dynamic,--compress-relocations)
src=fluid.c
target=fluid.wasm
case "${1:-live}" in
  live) ;;
  test) flags+=(-DFLUID_TEST); target=check.wasm ;;
  reference) src=apic-reference.c; target=reference.wasm ;;
  *) exit 2 ;;
esac
"$CC" "${flags[@]}" "${link[@]}" -I. "$src" -o linked.wasm
python3 stamp.py fresh.wasm
rm linked.wasm
mv fresh.wasm "$target"
