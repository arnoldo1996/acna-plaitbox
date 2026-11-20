# Local modifications to the vendored Plaits / stmlib sources

The files below differ from upstream. They were changed to (a) make the portable DSP compile and
behave correctly on desktop toolchains (MSVC in particular) and (b) add a float output path. No
synthesis algorithm, oscillator or envelope was altered.

Upstream commits:

* `plaits` and `resources`: `pichenettes/eurorack` commit `f4cfa7697095a28d292bff758beb51deb49b5a86`
  (sparse checkout of `plaits/dsp`, `plaits/resources*`, `plaits/user_data.h`, `stmlib`)
* `stmlib`: submodule commit `e3bd7c9cc00e4364166f9905c0509b6ffd0535ec`

The vendored trees are checked in as plain files (no nested `.git`) so that local modifications are
versioned with the product. To refresh them, re-clone upstream, re-apply the changes below and
update the commit hashes in this file.

## 1. `plaits/dsp/fm/algorithms.h`

MSVC rejects the declaration-only explicit specialisations of the static members
`Algorithms<4>::opcodes_`, `Algorithms<4>::renderers_`, `Algorithms<6>::opcodes_` and
`Algorithms<6>::renderers_` (error C2737). The definitions with initialisers live in
`algorithms.cc`. The declarations are now guarded with `#if !defined(_MSC_VER)`.

## 2. `plaits/resources.cc`

`lookup_table_i32_table[] = {}` is a zero-sized array, which is a GCC extension and a hard error on
MSVC (C2466). The table is never referenced by the DSP, so it now contains a single `NULL`
sentinel. Runtime behaviour is unchanged.

## 3. `stmlib/utils/dsp.h`

The declarations use the GCC attribute `__attribute__((always_inline))` on inline functions.
A portable `STMLIB_INLINE_ATTRIBUTE` macro now expands to nothing on MSVC and to the original
attribute elsewhere. Inlining hints only; no semantic change.

## 4. Float output path: `plaits/dsp/voice.{h,cc}`, `plaits/dsp/fx/low_pass_gate.h`

The hardware voice returns 16-bit frames. The workstation needs full float precision, so a parallel
output path was added:

* `Voice::FloatFrame`, `Voice::RenderFloat` and a private templated `Voice::RenderImpl` (the original
  `Voice::Render` now forwards to it, so both paths share one implementation);
* `ChannelPostProcessor::ProcessFloat` and `LowPassGate::ProcessFloat`, which perform the same LPG
  and limiter processing in the fixed-point domain and scale to float instead of quantising.

Gain staging and envelope behaviour are unchanged. The float path differs from the hardware path
only in the final conversion: no `Clip16` saturation (peaks above 0 dBFS are preserved) and no
16-bit quantisation.

## 5. Build-time define: `TEST`

The portable build defines `TEST` (see root `CMakeLists.txt`). Upstream uses it to:

* drop `IN_RAM` linker-section attributes (`stmlib/stmlib.h`);
* replace the STM32 flash accessor in `plaits/user_data.h` with a null-returning stub.

## 6. Excluded files

The sparse checkout excludes the STM32 firmware, drivers, bootloader, hardware design files and the
nested `stmlib/third_party/STM/CMSIS` headers. These are not needed by, and are not distributed
with, the desktop engine.
