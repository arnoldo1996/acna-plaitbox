# ACNA PLAITBOX

**Autonomous generative music workstation — 16-voice Plaits-based synthesis engine.**

This repository contains the C++ engine, offline verification tooling and (as it lands) the
standalone / VST3 front ends described in the ACNA PLAITBOX technical specification.

Current state: **M0 — technical foundation complete.** The portable Plaits DSP is integrated,
wrapped in an ACNA-owned adapter, all 16 product synthesis models are verified to produce audio
offline, and a 16-voice engine renders at roughly **17× realtime on one core at 48 kHz**.

---

## What exists today

| Area | Status |
| --- | --- |
| Vendored Mutable Instruments Plaits DSP (portable subset) | Done |
| MSVC / CMake desktop portability patches | Done |
| `PlaitsAdapter` (engine ownership, parameter mapping, gate handling, resampling) | Done |
| `VoiceInstance` / `VoiceManager` (16 independent voices, pan, level, mute/solo, tails) | Done |
| Model catalog (product model index → upstream engine slot) | Done |
| Offline WAV writer | Done |
| `acna_render_models` — per-model audio verification with pass/fail | Done |
| `acna_bench` — 16-voice realtime factor / CPU measurement | Done |
| `acna_demo` — reproducible 16-voice ensemble render | Done |
| `acna_dsp_tests` — 147 headless checks running under CTest | Done |
| JUCE standalone application | Next |
| VST3 plugin target | Next |
| Generative engine, Chronicle, export | Planned (M2–M5) |

---

## Quick start (Windows)

Requirements: Visual Studio 2022 (Desktop C++ workload) and CMake ≥ 3.22.

```powershell
# Configure and build
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8

# Test
ctest --test-dir build -C Release --output-on-failure

# Verify every synthesis model and render WAVs to ./renders
build\Release\acna_render_models.exe renders 4

# Render a 60 s 16-voice ensemble demo (listenable M0 proof of concept)
build\Release\acna_demo.exe renders\ensemble_demo.wav 60

# Measure the 16-voice engine (60 seconds of audio)
build\Release\acna_bench.exe 60
```

macOS / Linux use the same commands with the default generator
(`cmake -S . -B build && cmake --build build -j`).

---

## Verified results (this machine, Release, MSVC 19.44, x64)

All 16 models render audio with finite, in-range output:

```
#   model              bank   slot       peak        rms  status
0   Virtual Analogue   A         8     0.5276    0.09685  OK
1   Waveshaping        A         9     0.3290    0.07494  OK
2   FM                 A        10     0.5816    0.12117  OK
3   Grain / Formant    A        11     0.4094    0.07691  OK
4   Additive           A        12     0.7151    0.10518  OK
5   Wavetable          A        13     0.4521    0.05786  OK
6   Chord              A        14     0.6579    0.15812  OK
7   Speech             A        15     0.5323    0.05474  OK
8   Granular           B        16     0.5393    0.04795  OK
9   Filtered Noise     B        17     0.6072    0.10315  OK
10  Particle           B        18     0.4065    0.02072  OK
11  String             B        19     0.4114    0.02520  OK
12  Modal              B        20     0.7150    0.05733  OK
13  Bass Drum          B        21     0.6807    0.10118  OK
14  Snare Drum         B        22     0.4542    0.03749  OK
15  Hi-hat             B        23     0.5187    0.04350  OK
```

16 voices, all models, continuous retriggering:

```
Realtime factor  : 17.3x
One core usage   : 5.8 %
```

That leaves substantial headroom for effects, modulation, capture and the generative engine.
Numbers should be re-measured on each target platform before publishing performance claims.

### Listen to it

`acna_demo` renders a reproducible 60-second ensemble using all 16 models, a pentatonic scale and a
simple stepped pattern generator (a placeholder for the M2 generative engine):

```
renders/ensemble_demo.wav   (48 kHz, stereo, 32-bit float)
```

---

## Repository layout

```
acna-plaitbox/
├── CMakeLists.txt
├── README.md
├── THIRD_PARTY_NOTICES.md
├── Source/
│   ├── Core/
│   │   ├── Types.h              Voice roles, gate modes, VoiceConfig, model constants
│   │   ├── ModelCatalog.cpp     Product model index -> upstream engine slot
│   │   └── WavWriter.{h,cpp}    Dependency-free WAV writer (offline render / export)
│   └── DSP/
│       ├── PlaitsAdapter.{h,cpp}   One Plaits instance: params, gate, engine clock, resampling
│       ├── VoiceInstance.{h,cpp}   Musical voice: note lifecycle, level/pan, tail retirement
│       └── VoiceManager.{h,cpp}    16 voices, mix, mute/solo, activity reporting
├── Tools/
│   ├── render_models/main.cpp   Per-model audio verification (exit code 1 on failure)
│   ├── demo/main.cpp            Reproducible 16-voice ensemble demo
│   └── bench/main.cpp           16-voice offline benchmark
├── Tests/
│   └── dsp_tests.cpp            Headless test suite (CTest)
└── third_party/
    └── eurorack/                Mutable Instruments plaits + stmlib (sparse checkout, MIT)
        └── ACNA_MODIFICATIONS.md
```

---

## Architecture notes that constrain everything else

These were discovered while porting the firmware DSP and are load-bearing decisions.

### 1. The Plaits engine clock is not quite 48 kHz

`plaits/dsp/dsp.h` compiles the engine for 48 kHz (`kSampleRate`), but its pitch reference is derived
from the hardware's real I²S frame clock, `kCorrectedSampleRate = 47872.34 Hz`. Consuming engine
samples at 48000 therefore puts every voice **4.6 cents sharp** — a defect a mastering engineer would
hear immediately.

The adapter renders 12-sample control blocks (the hardware's `kBlockSize`, which envelope timing is
calibrated for) and resamples from **47872.34 Hz** to the host rate. A4 measures 440.00 Hz, and the
tuning is covered by a Goertzel-based regression test.

Consequence: at 96/192 kHz the engine costs proportionally more CPU, and the resampler is the first
thing to upgrade (polyphase / JUCE `LagrangeInterpolator`) before release.

### 2. Sixteen voices are sixteen full synthesis instances

Each voice owns a complete `plaits::Voice` with all engines and its own 32 KB scratch allocator
block. Nothing is shared except immutable lookup tables in `resources.cc` (read-only, ~380 KB).
This is exactly the product model: a voice is an instrument, not a MIDI note.

### 3. Upstream exposes 24 engine slots; the product exposes 16

The current firmware register holds 24 engines (the 16 original models plus 8 added later).
The 16 original models occupy **slots 8..23**. `ModelCatalog.cpp` maps product model `0..15` to
slots `8..23`, preserving the bank A / bank B ordering in the specification. The extra engines can
be surfaced later without touching the adapter.

Selection uses Plaits' own hysteresis quantizer (`patch.engine` is the engine index, not a
normalised 0..1 value — the firmware UI increments it directly).

### 4. Engine output is 16-bit

`Voice::Render` writes signed 16-bit frames (the hardware DAC format); the adapter converts to
float at 1/32768. Quantisation sits around −96 dBFS, inaudible in practice, but a float post
processor is a planned adapter-level improvement for the product release.

### 5. User-wavetable / speech data lives in flash on the hardware

`plaits/user_data.h` reads a flash slot at `0x08007000`. Portable builds compile with `TEST`,
which replaces it with a null accessor: the Wavetable engine falls back to its internal wave
selection and the Speech engine uses its built-in SAM/naive synthesis paths. Both were verified
audible. Factory user-wavetable banks are a later content task.

### 6. Gate modes map to hardware behaviour

* `GateMode::Enveloped` → `trigger_patched = true`: rising gate edges retrigger the internal decay
  envelope and the low-pass gate. Correct for plucks, percussion, melodic lines.
* `GateMode::Sustained` → `trigger_patched = false`: the LPG is bypassed and the voice runs
  continuously. Correct for drones and textures.

Note the hardware delays triggers by ~1 ms; the voice layer enforces a 10 ms minimum gate.

### 7. The generative engine must not know about Plaits

`VoiceInstance` exposes only `noteOn` / `noteOff` / parameter setters. The sequencer, evolution
controller and (future) MIDI input all target that surface, so additional synthesis backends can be
added behind it without touching musical intelligence — as required by the specification.

---

## Threading (planned, M1)

The DSP core is currently single-threaded and allocation-free after `prepare()`. The intended
runtime split matches the specification:

| Domain | Responsibility |
| --- | --- |
| Audio thread | `VoiceManager::render`, lock-free event consumption |
| Generation thread | Musical decisions, pattern evolution |
| Scheduler | Timestamped event preparation |
| UI thread | Parameter edits via a lock-free command queue |
| Storage thread | Capture, snapshots, export |

Parameter updates are currently direct setters; they will become atomically-published snapshots
before the plugin target lands.

---

## Roadmap

| Milestone | Scope | Status |
| --- | --- | --- |
| M0 | Portable DSP, adapter, voice manager, verification harness, tests, licensing | **Complete** |
| M1 | JUCE standalone + VST3 targets, real-time audio device, parameter state, presets | Next |
| M2 | Groovebox sequencer, Euclidean/pattern generation, event scheduler | Planned |
| M3 | Musical memory, motif lineage, evolution controller, eternal mode | Planned |
| M4 | Chronicle capture, rolling buffer, bookmarks, frozen branches | Planned |
| M5 | Arrangement, MIDI/stem/audio export, sample packs, project archives | Planned |
| M6 | Optimisation, cross-platform, host compatibility, installers | Planned |

---

## Licensing

Plaits and stmlib are MIT licensed by Emilie Gillet / Mutable Instruments. The original copyright
notices are preserved in `third_party/eurorack`, every local modification is documented in
`third_party/eurorack/ACNA_MODIFICATIONS.md`, and full attribution is in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

PLAITBOX is an independent ACNA product. It is **not** an official Mutable Instruments product and
does not use Mutable Instruments trademarks. The licence for ACNA's own source code is not yet
declared in this repository.
