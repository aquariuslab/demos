<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/mark-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/mark.svg">
  <img alt="fluid" src="assets/mark.svg" width="112">
</picture>

# aquarius fluid

build this checkout next to aquarius-website, aquarius-water, aquarius-beach and aquarius-brot. the website lends fluid its memory, observer and worker. the shared stage owns the lifetime of a visit. open the assembled site to run fluid.

## run

use clang and llvm-objdump from llvm, python 3, node and the website's installed esbuild. from this directory run the following commands.

```sh
export PATH="/opt/homebrew/opt/llvm/bin:$PATH"
python3 build.py
bash native/build.sh test
node tests/extremes.mjs
node tests/turn.mjs 720
node tests/phase.mjs
```

build the other three worlds and the apex site, then run the website's apex/assemble.py with a fresh destination. serve the resulting directory with cross-origin isolation on loopback. open /fluid/ or tap fluid on the first page.

drag the stone or the paddle. tap a point to follow it. two fingers rotate and zoom. a clock tap reverses the running flow or returns a paused positive date to zero. tap at zero to start forward. hold to return to the preceding intervention, or slide to choose a date. space pauses the visit. the computer shows the current field.

## rewind

the particle law in native/fluid.c uses integer momentum, fixed-point tank coordinates, coupled thermal modes and a shared grid of deposited mass. the contact projection uses the original vessel and obstacle geometry. each substep kicks and then drifts. its inverse drifts backward, undoes heat exchange and contact, then subtracts the same pressure and gravity. the density changes at the original eight nodes as each parcel moves. crossing an emission date changes the active prefix. the inlet coordinates already exist and are carried back through the inverse.

a pose swaps with the corresponding control in its original input slot. there are 131,072 such slots at 32 bytes each. free evolution writes no control and records no date. a new touch after a reversal forks the existing visit. discarding a future by changing its input is a separate operation from undoing motion. seeks take work proportional to the dates crossed. the tests keep their own reference digests outside the application.

the display, computer view and picking read the live publication. only one child has a writer at a time. the cover and fluid.aquariuslab.org open the same program. opening a different world can retire this visit. a new visit may initialize once. a reverse step inside a visit cannot initialize, replay from zero or allocate a past frame.

## reference

the earlier apic projection and its reference coefficients remain available with `bash native/build.sh reference`. this builds native/reference.wasm for comparison only. it is excluded from the edition. the reversible law has a different numerical trajectory. the 24 apic checks apply to the reference alone. the live solver's tests cover the actual state, independent changes to momentum and heat, mass, obstacles, input paths, alternate turns and terminal momentum cases.


## release

the site builds the public entry with `python3 build.py --prebuilt` using the checked-in webassembly program. the website repository binds the same authenticated edition to the direct url and the cover. the five physical substeps of each date can be observed independently. a grip stores its substep in its original 32-byte record. pressure values are shared by all particles addressing the same grid node during each kick.

to compare against a prior build, pass its webassembly file to `node tests/common-node.mjs` and `node tests/sweeps.mjs`. both tests compare the field and published coordinates across the return.
