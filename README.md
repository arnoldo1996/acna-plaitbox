# ACNA PLAITBOX

**Autonomous generative music workstation — 16-voice Plaits-based synthesis engine.**

This repository contains the C++ engine, the autonomous generation system with long-form evolution and
musical memory, the JUCE standalone application and VST3 instrument, and the offline verification
tooling described in the ACNA PLAITBOX technical specification.

Current state: **M3 complete.** The instrument composes over hours: intent drives Euclidean patterns,
motifs mutate and are recalled from their lineage, a section-based evolution controller shapes the arc
of a session, and randomisation covers both sound design and material. It runs in a console-style
standalone application and VST3 instrument, passing pluginval at strictness 10 including editor
automation, background-thread state and parameter fuzzing.

![ACNA PLAITBOX console](docs/editor-m3.png)

---

## What exists today

| Area | Status |
| --- | --- |
| Vendored Mutable Instruments Plaits DSP (portable subset) | Done |
| Float output path, band-limited sinc resampler, exact 440 Hz tuning | Done |
| 16 independent voices with pan, level, mute/solo and tail retirement | Done |
| Lock-free event queue + tear-free parameter snapshots | Done |
| Autonomous generation engine (intent, patterns, motifs, evolution) | Done |
| Sample-accurate event scheduling inside the block | Done |
| Euclidean rhythms, polymeter, harmonic drift, swing | Done |
| **M3: evolution controller (arc, sections, autonomous transitions)** | **Done** |
| **M3: musical memory (motif lineage, generations, reprise)** | **Done** |
| **Randomisation (per voice, whole ensemble + new material seed)** | **Done** |
| Console UI: navigation, visualiser, 16-voice surface, inspector | Done |
| Host automation for every generation parameter | Done |
| JUCE 9 standalone application + VST3 instrument | Done |
| Plugin state save/restore (voices, generator seed, intent) | Done |
| Offline WAV writer | Done |
| `acna_generate` — offline render of the generative engine | Done |
| `acna_render_models` — per-model audio verification | Done |
| `acna_bench` — 16-voice realtime factor / CPU measurement | Done |
| `acna_soak` — long-duration stability / memory-growth test | Done |
| `acna_dsp_tests` — 3,336 headless checks under CTest | Done |
| `acna_plugin_smoke` — headless processor, MIDI, generation, randomisation, state | Done |
| Capture, composition, arrangement, export | Planned (M4–M5) |

---

## Quick start (Windows)

Requirements: Visual Studio 2022 (Desktop C++ workload) and CMake ≥ 3.22. JUCE 9.0.6 is fetched
automatically at configure time (pinned URL + SHA-256); there is nothing to install by hand.

```powershell
# Configure and build (engine + tools + standalone + VST3)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8

# Run the standalone application (starts stopped; press Play or Space)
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

> For automated screenshots or smoke runs, set `ACNA_AUTOPLAY=1` to start the transport on launch.
> Normal launches always start stopped.

---

## The generative engine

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
| Swing | Delays off-beat steps |
| Tempo | 40–220 BPM standalone; host tempo takes over in a DAW |

### Pattern and event layers (FR-03 levels 3–4)

* **Roles**: every voice has a musical role — drone, texture, bass, chord, melody, lead, percussion,
  experimental — and the generator writes material appropriate to it.
* **Euclidean layers** over 16 steps for bass and percussion.
* **Polymeter**: independent pattern lengths per voice (16, 12, 11, 15, 24, 28, 32, 64 steps), so the
  ensemble drifts instead of looping in lockstep.
* **Sample accuracy**: events carry sample offsets; the voice renders segments between them.
* **Deterministic recall**: everything derives from a session seed saved with the plugin state.

### Long-form evolution (M3)

* **Arc**: a slow 5–240 minute cycle that opens quiet, builds through the middle, and settles at the
  end — a shape for an entire session rather than a loop.
* **Sections**: Emergence, Development, Climax, Drift and Return. The controller walks between them
  autonomously, with section length and transition bias set by **Structure** (low = long, stable
  sections; high = frequent jumps and more extremes). Section state drives density/energy multipliers.
* **Autonomous transitions**: no scene list to maintain; the macro shape is generated too.

### Musical memory (M3, FR-03 level 5)

* Every voice keeps a motif with an identity: `MOTIF 017 · GEN 3`.
* Accepted mutations create a new generation with a parent link, stored in a six-entry lineage.
* **Memory** controls how often an older motif is recalled — a reprise — so material returns with its
  identity intact instead of being replaced by randomness.
* The inspector shows the selected voice's current motif, generation and reprise state.
* Memory is bounded (six motifs per voice, fixed storage) and fully deterministic from the seed.

### Randomisation

* **RANDOMISE VOICE** (inspector): new harmonics, timbre, morph, decay, colour, pan and aux within
  musical limits, keeping the model and role.
* **RANDOM** (transport): randomises the whole ensemble's sound design and rolls a new material seed.
* Keyboard: `Space` play/pause, `S` new seed, `R` randomise all.

### Console UI

* top navigation (Generate / Capture / Compose / Arrange / Mix / Export — only Generate is live in M3)
* live generation visualiser with tempo / bar / step and transport LEDs
* generation controls, key/scale, and the M3 long-form controls (Structure, Memory, Arc)
* session panel with the current section and arc progress
* voice inspector with model, role, sound controls, motif lineage and per-voice randomise
* engine telemetry (active voices, CPU, peak, master)
* 16-voice console: level knob, illuminated pad, click to select, shift-click to mute

---

## Verified results (this machine, Release, MSVC 19.44, x64)

```
16 voices, all models, continuous retriggering
Realtime factor  : 11.7x
One core usage   : 8.5 %

Soak: 120 s audio, 100 events/s, parameter and model churn
Realtime factor  : 14.1x
Dropped events   : 0
Memory growth    : 0.00 MB after warm-up
Result           : PASS

Generative render, 90 s at 96 BPM
Notes emitted    : 1,982 across 16 voices
Bars             : 36
Section          : DRIFT
Result           : OK

M3 test: 30 s at 180 BPM, 3 s arc, evolution 1.0
Section changes  : 2
Motif generation : 10
Determinism      : identical lineage and bar count from the same seed
```

Plugin validation (pluginval 1.x, strictness 10, VST3, Windows x64): **SUCCESS** — cold/warm open,
editor, editor automation, audio processing, state restore, background-thread state, parameter thread
safety and parameter fuzzing.

### Listen

* `renders/generative_demo.wav` — 90 s of the autonomous engine with M3 structure
* `renders/ensemble_demo.wav` — the fixed-pattern M0 demo for comparison
* `renders/model_00…15_*.wav` — isolated model verification renders

---

## Using the instrument

**Transport.** Launches stopped. `PLAY` / `Space` starts generation; `GENERATE` mutes the generator
without stopping MIDI input; `SEED` rolls new material; `RANDOM` randomises the ensemble. In a DAW the
host transport drives generation, and the UI transport can audition while the host is stopped.

**MIDI.** `ROUND ROBIN` spreads notes across all enabled voices; `VOICE PER CHANNEL` routes MIDI
channel *n* to voice *n*; the on-screen keyboard feeds the same path.

**Voices.** Click a pad (or drag a knob) to select; the inspector edits model, role, sound, pan, mute,
solo and drone mode, shows the motif lineage and randomises the voice. Shift-click a pad to mute.

### Known M3 limits

* Capture/Compose/Arrange tabs are placeholders (M4–M5).
* Per-voice parameters are not host-automatable yet; master and generation parameters are.
* Section transitions are bar-quantised; phrase-level patterns and scene arrangement are M4/M5 work.
* No MIDI export, stems or multi-output buses yet.
* The editor is fixed-size (1200×800) and relies on JUCE's DPI scaling.

---

## Repository layout

```
acna-plaitbox/
├── CMakeLists.txt                Engine, generator, tools, tests + JUCE targets
├── README.md
├── THIRD_PARTY_NOTICES.md
├── docs/editor-m3.png            Console UI screenshot
├── Source/
│   ├── Core/                     Types, model catalog, SPSC queue, seqlock, WAV writer
│   ├── DSP/                      Plaits adapter, voices, mixer
│   ├── Generation/
│   │   ├── Musical.{h,cpp}         Scales, intent, Euclidean rhythms, RNG
│   │   └── GenerativeEngine.{h,cpp} Clock, patterns, memory, evolution, scheduling
│   └── Plugin/                   JUCE processor and console editor
├── Tools/
│   ├── generate/                Offline generative render
│   ├── render_models/           Per-model audio verification
│   ├── demo/, bench/, soak/     Fixed demo, benchmark, stability test
│   └── plugin_smoke/            Headless processor/MIDI/generation test
├── Tests/dsp_tests.cpp          Engine + generator + memory tests (CTest)
└── third_party/eurorack/        Plaits + stmlib (MIT), patches documented
```

---

## Architecture notes

### 1. The Plaits engine clock is not quite 48 kHz

`plaits/dsp/dsp.h` compiles for 48 kHz but derives pitch from the hardware I²S clock
(`47872.34 Hz`). Consuming at 48000 would be 4.6 cents sharp. The adapter renders 12-sample control
blocks and resamples with a 24-tap Kaiser-windowed sinc kernel. A4 = 440.00 Hz at every host rate.

### 2. Sixteen voices are sixteen synthesis instances

Each voice owns a complete `plaits::Voice` and a 32 KB scratch allocator; only lookup tables are
shared. A voice is an instrument, not a MIDI note.

### 3. Upstream has 24 engine slots; the product exposes 16

The 16 original models occupy slots 8..23, mapped by `ModelCatalog.cpp` in specification order.

### 4. Audio is float end to end

`Voice::RenderFloat` (added upstream, documented) removes the hardware's 16-bit quantisation. The
plugin's safety limiter owns overshoot.

### 5. Event timing is sample accurate

`VoiceEvent` carries a sample offset; the voice sorts the block's events and renders DSP segments
between them, so swing and step timing do not quantise to block boundaries.

### 6. Everything is lock-free across the control/audio boundary

SPSC queues for notes, seqlock snapshots for parameters, atomics for telemetry. The audio thread never
locks, allocates or blocks; a full queue drops events instead of stalling.

### 7. The generator is independent of Plaits

`GenerativeEngine` sees voices as roles and note sinks. New synthesis backends can be added behind
`VoiceInstance` without touching musical intelligence.

---

## Roadmap

| Milestone | Scope | Status |
| --- | --- | --- |
| M0 | Portable DSP, adapter, float path, resampler, lock-free boundary, verification, soak | **Complete** |
| M1 | JUCE standalone + VST3, editor, MIDI routing, plugin state, automation, pluginval | **Complete** |
| M2 | Autonomous generator, Euclidean/pattern/motif engine, sample-accurate scheduler, console UI | **Complete** |
| M3 | Evolution controller, sections, musical memory/lineage, randomisation | **Complete** |
| M4 | Chronicle capture, rolling buffer, bookmarks, frozen branches | Next |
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
