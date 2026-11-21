# ACNA PLAITBOX

**Autonomous generative music workstation — 16-voice Plaits-based synthesis engine.**

This repository contains the C++ engine, the autonomous generation system with long-form evolution and
musical memory, the Chronicle capture subsystem, the JUCE standalone application and VST3 instrument,
and the offline verification tooling described in the ACNA PLAITBOX technical specification.

Current state: **M4 complete.** The instrument composes over hours, remembers its material, and now
captures itself: a disk-backed rolling buffer, continuous recording with crash recovery, moment
bookmarks, and frozen development branches that restore the exact musical state. It runs in a
console-style standalone application and VST3 instrument, passing pluginval at strictness 10.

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
| Evolution controller (arc, sections, autonomous transitions) | Done |
| Musical memory (motif lineage, generations, reprise) | Done |
| Randomisation (per voice, whole ensemble + new material seed) | Done |
| **M4: disk-backed rolling capture buffer (30 s – 30 min)** | **Done** |
| **M4: moment capture with audio + restorable state** | **Done** |
| **M4: continuous recording with crash recovery** | **Done** |
| **M4: development branches (freeze/restore the session)** | **Done** |
| **M4: automatic moment detection (energy surges)** | **Done** |
| Console UI: navigation, visualiser, 16-voice surface, inspector | Done |
| **Capture page: settings, actions, capture list** | **Done** |
| Host automation for every generation parameter | Done |
| JUCE 9 standalone application + VST3 instrument | Done |
| Plugin state save/restore (voices, generator seed, intent) | Done |
| `acna_generate` — offline render of the generative engine | Done |
| `acna_render_models` — per-model audio verification | Done |
| `acna_bench` — 16-voice realtime factor / CPU measurement | Done |
| `acna_soak` — long-duration stability / memory-growth test | Done |
| `acna_dsp_tests` — headless engine, generator and capture tests | Done |
| `acna_plugin_smoke` — headless processor, generation, capture and state | Done |
| Composition, arrangement, export | Planned (M5) |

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
# Engine, generator, capture + soak + headless plugin tests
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

> Automation hooks: `ACNA_AUTOPLAY=1` starts the transport on launch, `ACNA_TAB=n` opens a given tab,
> `ACNA_CAPTURE_DIR=<path>` overrides the capture folder. Normal launches start stopped.

---

## Chronicle: capture and musical memory (M4)

![Chronicle capture page](docs/editor-m4.png)

Chronicle runs continuously in the background. The audio thread only copies into a lock-free ring; a
writer thread owns all file I/O.

**Rolling buffer.** A fixed-size circular file holds the last 30 s / 1 min / 5 min / 15 min / 30 min of
master output at the device sample rate. It survives as long as the app runs and never grows in RAM.

**Moment capture.** `CAPTURE MOMENT` (or `C`) writes the last N seconds (15 s – 2 min) to a WAV in
`Documents/ACNA PLAITBOX/Captures`, together with a `.meta` sidecar (name, kind, length, bar, seed,
timestamp) and a `.state` file containing the complete plugin state: every voice, the generator seed,
intent, section, and the M2/M3 parameters. The living session is never interrupted.

**Continuous recording.** `RECORD` streams to a `.part.wav`, refreshing the WAV header every few
seconds. If the app or machine dies, the next launch finalises the file and lists it as
`Recovered recording`. Clean stops produce a normal `Continuous recording` entry.

**Development branches.** `DEVELOP BRANCH` (or `B`) captures audio + state as a branch. `LOAD` restores
that state and stops the transport, giving you the frozen moment to develop while the original session
remains exactly where it was: reopen the living session state (or keep playing) and the generator
continues from its own trajectory.

**Automatic moments.** `AUTO MOMENTS` watches for energy surges (fast RMS against a slow average, with a
25 s cooldown) and bookmarks them. It is deliberately conservative: density and loudness alone rarely
make a moment interesting, so the threshold is high and the cooldown long.

**Files.**

```
Documents/ACNA PLAITBOX/Captures/
    rolling.raw                 circular capture buffer (transient)
    moment_20261121_180208.wav
    moment_20261121_180208.meta
    moment_20261121_180208.state
    branch_..., continuous_..., auto_..., recovered_...
```

`LOAD` on a row restores its state. `REVEAL` opens the folder. `DELETE` removes the audio, metadata
and state together.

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

* Roles: drone, texture, bass, chord, melody, lead, percussion, experimental.
* Euclidean layers over 16 steps for bass and percussion.
* Polymeter: independent pattern lengths (16, 12, 11, 15, 24, 28, 32, 64 steps) per voice.
* Sample-accurate events: the voice renders segments between timestamped events.
* Deterministic recall: everything derives from the session seed.

### Long-form evolution (M3)

* Arc: a 5–240 minute cycle that opens quiet, builds through the middle, and settles.
* Sections: Emergence, Development, Climax, Drift and Return, walked autonomously. Structure controls
  section length and transition bias; section state drives density and energy multipliers.

### Musical memory (M3)

* Motif identity with generations: `MOTIF 017 · GEN 3`.
* Six-entry lineage per voice with parent links; Memory recalls older motifs as reprises.
* Bounded, deterministic, shown in the inspector.

### Randomisation

* `RANDOMISE VOICE` re-rolls sound parameters within musical limits, keeping model and role.
* `RANDOM` randomises the ensemble and rolls a new material seed.

### Console and shortcuts

| Key | Action |
| --- | --- |
| `1` … `6` | Switch page (Generate, Capture, Compose, Arrange, Mix, Export) |
| `Space` | Play / pause generation |
| `C` / `B` | Capture moment / develop branch |
| `S` / `R` | New seed / randomise all |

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
Bars             : 36, section DRIFT
Result           : OK

Chronicle (headless)
Rolling buffer   : 3.00 s buffered, 0 dropped blocks
Moment capture   : 2.00 s WAV + state, restored byte-identically
Continuous       : stopped and finalised
Crash recovery   : interrupted .part.wav finalised on next scan
```

Plugin validation (pluginval 1.x, strictness 10, VST3, Windows x64): **SUCCESS** — cold/warm open,
editor, editor automation, audio processing, state restore, background-thread state, parameter thread
safety and parameter fuzzing.

### Listen

* `renders/generative_demo.wav` — 90 s of the autonomous engine with M3 structure
* `renders/ensemble_demo.wav` — the fixed-pattern M0 demo for comparison
* `renders/model_00…15_*.wav` — isolated model verification renders

---

## Known M4 limits

- Captures can be restored and revealed, but there is no in-app audio audition player yet (M5 export
  workflow).
- No MIDI/pattern extraction from a capture yet; the state file already contains everything needed.
- Rolling capture stores uncompressed float audio; long windows cost disk, not RAM.
- Automatic detection is a simple energy-surge heuristic; spectral/motif analysis arrives with M6.
- Compose/Arrange/Mix/Export tabs remain placeholders (M5).
- Per-voice parameters are still not host-automatable; master and generation parameters are.

---

## Repository layout

```
acna-plaitbox/
├── CMakeLists.txt                Engine, generator, capture, tools, tests + JUCE targets
├── README.md
├── THIRD_PARTY_NOTICES.md
├── docs/                         Console and capture screenshots
├── Source/
│   ├── Core/                     Types, model catalog, SPSC queue, seqlock, WAV writer
│   ├── DSP/                      Plaits adapter, voices, mixer
│   ├── Generation/               Scales, intent, Euclidean rhythms, evolution, memory
│   ├── Capture/                  Chronicle rolling buffer, captures, recovery
│   └── Plugin/                   JUCE processor and console editor
├── Tools/                        generate, render_models, demo, bench, soak, plugin_smoke
├── Tests/dsp_tests.cpp           Engine + generator + memory + capture tests
└── third_party/eurorack/         Plaits + stmlib (MIT), patches documented
```

---

## Architecture notes

### 1. The Plaits engine clock is not quite 48 kHz

`plaits/dsp/dsp.h` compiles for 48 kHz but derives pitch from the hardware I²S clock (47872.34 Hz).
The adapter renders 12-sample control blocks and resamples with a 24-tap Kaiser-windowed sinc kernel.
A4 = 440.00 Hz at every host rate.

### 2. Audio is float end to end

`Voice::RenderFloat` (added upstream, documented) removes the hardware's 16-bit quantisation; the
plugin's safety limiter owns overshoot.

### 3. Event timing is sample accurate

`VoiceEvent` carries a sample offset; `VoiceInstance` sorts the block's events and renders DSP
segments between them.

### 4. Lock-free control/audio boundary

SPSC queues for notes, seqlock snapshots for parameters, atomics for telemetry, and a ring buffer for
capture. The audio thread never locks, allocates, touches disk or blocks.

### 5. Capture is a separate subsystem

Chronicle owns one writer thread, the circular file, the continuous stream and all metadata. It is
JUCE-free and covered by the headless test suite, including crash recovery. The processor only hands
it finished blocks and serialised state.

### 6. The generator is independent of Plaits

`GenerativeEngine` sees voices as roles and note sinks, so capture and composition can evolve without
touching synthesis.

---

## Roadmap

| Milestone | Scope | Status |
| --- | --- | --- |
| M0 | Portable DSP, adapter, float path, resampler, lock-free boundary, verification, soak | **Complete** |
| M1 | JUCE standalone + VST3, editor, MIDI routing, plugin state, automation, pluginval | **Complete** |
| M2 | Autonomous generator, Euclidean/pattern/motif engine, sample-accurate scheduler, console UI | **Complete** |
| M3 | Evolution controller, sections, musical memory/lineage, randomisation | **Complete** |
| M4 | Chronicle rolling buffer, moments, continuous capture, recovery, branches | **Complete** |
| M5 | Composition, arrangement, MIDI/stem/audio export, sample packs, project archives | Next |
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
