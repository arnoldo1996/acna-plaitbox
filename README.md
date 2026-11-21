# ACNA PLAITBOX

**Autonomous generative music workstation — 16-voice Plaits-based synthesis engine.**

This repository contains the C++ engine, the autonomous generation system, the JUCE standalone
application and VST3 instrument, and the offline verification tooling described in the ACNA PLAITBOX
technical specification.

Current state: **M2 complete.** The instrument now composes: a musical-intent layer drives Euclidean
patterns, evolving motifs, harmonic drift and per-voice polymeter, scheduled with sample accuracy into
the 16 Plaits voices. It runs in a console-style standalone application and VST3 instrument whose
layout follows the hardware product direction, and it passes pluginval at strictness 10 including
editor automation, background-thread state and parameter fuzzing.

![ACNA PLAITBOX console](docs/editor-m2.png)

---

## What exists today

| Area | Status |
| --- | --- |
| Vendored Mutable Instruments Plaits DSP (portable subset) | Done |
| Float output path, band-limited sinc resampler, exact 440 Hz tuning | Done |
| 16 independent voices with pan, level, mute/solo and tail retirement | Done |
| Lock-free event queue + tear-free parameter snapshots | Done |
| **Autonomous generation engine (intent, patterns, motifs, evolution)** | **Done** |
| **Sample-accurate event scheduling inside the block** | **Done** |
| **Euclidean rhythms, polymeter, harmonic drift, swing** | **Done** |
| **Console UI: navigation, live visualiser, 16-voice surface, inspector** | **Done** |
| **Host automation for every generation parameter** | **Done** |
| JUCE 9 standalone application | Done |
| VST3 instrument, pluginval strictness 10 | Done |
| Plugin state save/restore (voices + generator seed) | Done |
| Offline WAV writer | Done |
| `acna_generate` — offline render of the generative engine | Done |
| `acna_render_models` — per-model audio verification | Done |
| `acna_bench` — 16-voice realtime factor / CPU measurement | Done |
| `acna_demo` — fixed-pattern 16-voice ensemble render | Done |
| `acna_soak` — long-duration stability / memory-growth test | Done |
| `acna_dsp_tests` — 3,328 headless checks under CTest | Done |
| `acna_plugin_smoke` — headless processor, MIDI, generation and state test | Done |
| Capture, composition, arrangement, export | Planned (M4–M5) |

---

## Quick start (Windows)

Requirements: Visual Studio 2022 (Desktop C++ workload) and CMake ≥ 3.22. JUCE 9.0.6 is fetched
automatically at configure time (pinned URL + SHA-256); there is nothing to install by hand.

```powershell
# Configure and build (engine + tools + standalone + VST3)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8

# Run the standalone application (generation starts immediately)
build\AcnaPlaitbox_artefacts\Release\Standalone\ACNA PLAITBOX.exe

# The VST3 bundle
build\AcnaPlaitbox_artefacts\Release\VST3\ACNA PLAITBOX.vst3
```

For a DSP-only build (no JUCE download, useful on CI or a headless box):

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DACNA_BUILD_PLUGIN=OFF
```

Tests and offline tools:

```powershell
# DSP suite + 20 s soak + headless plugin/generation test
ctest --test-dir build -C Release --output-on-failure

# Render the generative engine offline (wav, seconds, bpm, seed)
build\Release\acna_generate.exe renders\generative_demo.wav 90 96 305419896

# Verify every synthesis model and render WAVs to ./renders
build\Release\acna_render_models.exe renders 4

# Measure the 16-voice engine (60 seconds of audio)
build\Release\acna_bench.exe 60

# Long-duration stability run (default: one hour of audio; 86400 for 24 h)
build\Release\acna_soak.exe --seconds 3600
```

macOS / Linux use the same commands with the default generator
(`cmake -S . -B build && cmake --build build -j`). Plugin formats are selected in `CMakeLists.txt`
(`FORMATS VST3 Standalone`); add `AU` for macOS builds.

---

## The generative engine (M2)

The generator is a separate layer that knows nothing about Plaits. It pushes timestamped note events
into the voice queues; the voices execute them **at the exact sample** inside the audio block.

### Musical intent (FR-03 level 1)

| Control | Effect |
| --- | --- |
| Key / Scale | Root note and one of 10 scales (major, modes, harmonic minor, pentatonics, whole tone) |
| Density | Event frequency: Euclidean pulses for bass/percussion, rest probability for melody |
| Energy | Velocity, accents and register |
| Complexity | Melodic subdivision (8ths vs 16ths) and ornamentation |
| Evolution | Mutation rate of motifs and rhythms per pattern cycle |
| Stability | Pulls mutated motifs back toward their original shape |
| Harmonic Drift | How often the harmonic root moves around the scale |
| Swing | Delays off-beat steps for a shuffled feel |
| Tempo | 40–220 BPM standalone; host tempo takes over in a DAW |

### Composition and pattern layers (FR-03 levels 2–4)

* **Roles**: each voice has a musical role — drone, texture, bass, chord, melody, lead, percussion,
  experimental — and the generator writes material appropriate to it.
* **Euclidean layers**: bass and percussion use Euclidean pulse distributions over 16 steps.
* **Polymeter**: voices have independent pattern lengths (16, 12, 11, 15, 24, 28, 32, 64 steps), so
  the ensemble drifts instead of looping in lockstep.
* **Motifs**: melodic voices walk a stored motif; each pattern cycle mutates one interval, and
  `Stability` pulls it back toward the original.
* **Harmonic movement**: a shared harmonic root steps around the scale every few bars, driven by
  `Harmonic Drift`.
* **Deterministic recall**: everything derives from a session seed, saved with the plugin state. The
  same seed, intent and tempo reproduce the same material.

### Console UI

The editor faces the hardware product rather than a plugin window:

* top navigation (Generate / Capture / Compose / Arrange / Mix / Export — only Generate is live in M2)
* live generation visualiser with tempo/bar/step readout and transport LEDs
* left-hand generation controls and key/scale selection
* right-hand session panel, voice inspector and engine telemetry (voices, CPU, peak, master)
* 16-voice console: level knob, illuminated pad, activity glow, click to select, shift-click to mute
* transport: Generate, Play/Pause, New Seed, plus M4 placeholders for Capture and Develop

---

## Verified results (this machine, Release, MSVC 19.44, x64)

All 16 models render audio with finite, in-range output (see `acna_render_models` output in
`renders/`). Engine benchmarks:

```
16 voices, all models, continuous retriggering
Realtime factor  : 11.1x
One core usage   : 9.0 %

Soak: 120 s audio, 100 events/s, parameter and model churn
Realtime factor  : 14.3x
Dropped events   : 0
Memory growth    : 0.01 MB after warm-up
Result           : PASS
```

Generative render (`acna_generate`, 60 s at 96 BPM):

```
Notes emitted    : ~1,900 across 16 voices
Bars             : 24
Peak             : 0.64 (after 0.8 master trim)
Result           : OK
```

Plugin validation (pluginval 1.x, strictness 10, VST3, Windows x64): **SUCCESS** — cold/warm open,
editor, editor automation, audio processing, state restore, background-thread state, parameter thread
safety and parameter fuzzing.

### Listen

* `renders/generative_demo.wav` — 60 s of the autonomous engine
* `renders/ensemble_demo.wav` — the fixed-pattern M0 demo for comparison
* `renders/model_00…15_*.wav` — isolated model verification renders

---

## Using the instrument

**Transport.** In the standalone the generator starts running as soon as the app opens. `PLAY` /
`PAUSE` controls it. In a DAW the host transport drives generation, and the UI transport can audition
while the host is stopped. `GENERATE` mutes the generator without stopping MIDI input; `SEED` rolls new
material.

**MIDI.** Incoming notes play through the same engine as the generator:

* `ROUND ROBIN` spreads notes across all enabled voices (polysynth behaviour).
* `VOICE PER CHANNEL` routes MIDI channel *n* to voice *n* — sixteen instruments in one plugin.
* The on-screen keyboard feeds the same path.

**Voices.** Click a pad (or drag a knob) to select a voice; the inspector edits its model, role,
harmonics, timbre, morph, decay, colour, pan, mute, solo and drone mode. Shift-click a pad to mute.

**Master.** Host-automatable gain (−24…+6 dB, default −6 dB) into a safety limiter; individual models
may exceed unity on the float bus, which is normal.

### Known M2 limits

* Tab pages other than Generate are placeholders (Capture/Compose/Arrange are M4–M5).
* Per-voice parameters are not host-automatable yet; master and all generation parameters are.
* No multi-output buses, MIDI export, or capture yet.
* Pattern evolution is bar-quantised; phrase-level composition and motif lineage (M3) are next.
* The editor is fixed-size (1200×800) and relies on JUCE's DPI scaling.

---

## Repository layout

```
acna-plaitbox/
├── CMakeLists.txt                Engine, generator, tools, tests + JUCE targets
├── README.md
├── THIRD_PARTY_NOTICES.md
├── docs/editor-m2.png            Console UI screenshot
├── Source/
│   ├── Core/
│   │   ├── Types.h               Voice roles, gate modes, VoiceConfig, model constants
│   │   ├── ModelCatalog.cpp      Product model index -> upstream engine slot
│   │   ├── SpscQueue.h           Lock-free single-producer/consumer ring buffer
│   │   ├── ParameterPublisher.h  Seqlock parameter snapshots for the audio thread
│   │   └── WavWriter.{h,cpp}     Dependency-free WAV writer
│   ├── DSP/
│   │   ├── PlaitsAdapter.{h,cpp}   Plaits instance: params, gate, clock, resampler
│   │   ├── VoiceInstance.{h,cpp}   Events with sample offsets, params, level/pan, tails
│   │   └── VoiceManager.{h,cpp}    16 voices, mix, mute/solo, activity reporting
│   ├── Generation/
│   │   ├── Musical.{h,cpp}         Scales, musical intent, Euclidean rhythms, RNG
│   │   └── GenerativeEngine.{h,cpp} Clock, patterns, motifs, evolution, scheduling
│   └── Plugin/
│       ├── PluginProcessor.{h,cpp} MIDI routing, transport, parameters, state
│       └── PluginEditor.{h,cpp}    Console UI (look and feel, visualiser, strips)
├── Tools/
│   ├── generate/main.cpp        Offline generative render
│   ├── render_models/main.cpp   Per-model audio verification
│   ├── demo/main.cpp            Fixed-pattern 16-voice demo
│   ├── bench/main.cpp           16-voice offline benchmark
│   ├── soak/main.cpp            Long-duration stability test
│   └── plugin_smoke/main.cpp    Headless processor / MIDI / generation / state test
├── Tests/
│   └── dsp_tests.cpp            Engine + generator test suite (CTest)
└── third_party/
    └── eurorack/                Mutable Instruments plaits + stmlib (sparse checkout, MIT)
        └── ACNA_MODIFICATIONS.md
```

---

## Architecture notes

### 1. The Plaits engine clock is not quite 48 kHz

`plaits/dsp/dsp.h` compiles the engine for 48 kHz, but its pitch reference derives from the hardware
I²S clock (`kCorrectedSampleRate = 47872.34 Hz`). Consuming samples at 48000 would put every voice
4.6 cents sharp. The adapter renders 12-sample control blocks and resamples from 47872.34 Hz to the
host rate with a 24-tap Kaiser-windowed sinc kernel. A4 measures 440.00 Hz at 44.1/48/96/192 kHz.

### 2. Sixteen voices are sixteen synthesis instances

Each voice owns a complete `plaits::Voice` and its own 32 KB scratch allocator. Only immutable lookup
tables are shared. A voice is an instrument, not a MIDI note.

### 3. Upstream has 24 engine slots; the product exposes 16

The 16 original models occupy slots 8..23; `ModelCatalog.cpp` maps product models 0..15 onto them in
the specification's bank A/B order.

### 4. Audio is float end to end

The adapter calls `Voice::RenderFloat` (added upstream, documented) so voices sum at full float
precision. Models may exceed 0 dBFS; the plugin limiter owns the output.

### 5. Event timing is sample accurate

`VoiceEvent` carries a sample offset. `VoiceInstance::render` sorts the block's events, renders the
DSP in segments between them, and applies gate changes exactly where they belong. The generator
computes those offsets from the step grid and swing, so timing does not quantise to block boundaries.

### 6. Everything is lock-free across the control/audio boundary

Notes travel through an SPSC queue, parameters through a seqlock snapshot, and state flows back via
atomics. The audio thread never locks, allocates, or blocks; a full queue drops events rather than
stalling.

### 7. The generator is independent of Plaits

`GenerativeEngine` sees voices only as roles and note sinks. A different synthesis backend can be
added behind `VoiceInstance` without touching musical intelligence.

---

## Roadmap

| Milestone | Scope | Status |
| --- | --- | --- |
| M0 | Portable DSP, adapter, voice manager, float path, resampler, lock-free boundary, verification, soak | **Complete** |
| M1 | JUCE standalone + VST3, editor, MIDI routing, plugin state, automation, pluginval | **Complete** |
| M2 | Autonomous generator, Euclidean/pattern/motif engine, sample-accurate scheduler, console UI | **Complete** |
| M3 | Musical memory, motif lineage, evolution controller, eternal mode, phrase structure | Next |
| M4 | Chronicle capture, rolling buffer, bookmarks, frozen branches | Planned |
| M5 | Arrangement, MIDI/stem/audio export, sample packs, project archives | Planned |
| M6 | Optimisation, cross-platform, host compatibility, installers | Planned |

---

## Licensing

**Plaits and stmlib** are MIT licensed by Emilie Gillet / Mutable Instruments. Notices are preserved
in `third_party/eurorack`, modifications are documented in
`third_party/eurorack/ACNA_MODIFICATIONS.md`, and full attribution is in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

**JUCE 9** is dual-licensed under AGPLv3 and the commercial JUCE licence. It is fetched at configure
time and not committed. Shipping a closed-source ACNA PLAITBOX requires a commercial JUCE licence;
shipping under AGPLv3 requires publishing the complete corresponding source.

PLAITBOX is an independent ACNA product. It is **not** an official Mutable Instruments product and
does not use Mutable Instruments trademarks. The licence for ACNA's own source code is not yet
declared in this repository.
