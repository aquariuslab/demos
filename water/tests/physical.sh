#!/bin/sh
# Independent expanded contacts versus the vessel's closed channel sums.
set -eu
cd "$(dirname "$0")/.."
dir=$(mktemp -d)
trap 'rm -f "$dir/compare.wasm" "$dir/softspace_rods.wasm"; rmdir "$dir"' EXIT
cc=${WASM_CC:-clang}
if [ -z "${WASM_CC:-}" ] && [ -x /opt/homebrew/opt/llvm/bin/clang ]; then
  cc=/opt/homebrew/opt/llvm/bin/clang
fi
build() {
  "$cc" --target=wasm32 -std=c23 -O3 -flto -ffp-contract=off -fvisibility=hidden \
    -fno-builtin -mbulk-memory -nostdlib -Inative -Wl,--no-entry,--strip-all,--export-dynamic,--stack-first,-z,stack-size=8192 \
    "$1" -o "$dir/$2.wasm"
}
build native/softspace_rods.c softspace_rods
build tests/contact_projection.c compare
node tests/physical.mjs "$dir"
