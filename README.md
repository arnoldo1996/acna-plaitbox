# ACNA PLAITBOX

**Autonomous generative music workstation — 16-voice Plaits-based synthesis engine.**

This repository contains the C++ engine, the autonomous generation system with long-form evolution and
musical memory, the Chronicle capture subsystem, the offline composition/export pipeline, the JUCE
standalone application and VST3 instrument, and the verification tooling described in the ACNA
PLAITBOX technical specification.

Current state: **M5 complete.** The instrument composes over hours, remembers its material, captures
itself, and now renders finished work: a deterministic offline bounce with master, per-voice stems,
MIDI, loops and seed variations, packaged with a manifest and a restorable session snapshot. It runs in
a console-style standalone application and VST3 instrument, passing pluginval at strictness 10.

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
| Chronicle: rolling buffer, moments, branches, crash recovery | Done |
| **M5: deterministic offline render (faster than realtime)** | **Done** |
| **M5: master + per-voice stems + loop + seed variations** | **Done** |
| **M5: Standard MIDI File export (one track per voice)** | **Done** |
| **M5: export package with manifest + restorable session** | **Done** |
| **M5: Compose page with export settings, list and section timeline** | **Done** |
| Console UI: navigation, visualiser, 16-voice surface, inspector | Done |
| Host automation for every generation parameter | Done |
| JUCE 9 standalone application + VST3 instrument | Done |
| Plugin state save/restore (voices, generator seed, intent) | Done |
| `acna_generate`, `acna_render_models`, `acna_bench`, `acna_soak` | Done |
| `acna_dsp_tests` — engine, generator, memory, capture and export tests | Done |
| `acna_plugin_smoke` — processor, generation, capture, export and state | Done |
| Arrangement editing, flac/mp3, project archive | Planned (M6) |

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

DSP-only build (no JUCE download, useful on CI or a headless box):

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DACNA_BUILD_PLUGIN=OFF
```

Tests and offline tools:

```powershell
ctest --test-dir build -C Release --output-on-failure
build\Release\acna_generate.exe renders\generative_demo.wav 90 96 305419896
build\Release\acna_render_models.exe renders 4
build\Release\acna_bench.exe 60
build\Release\acna_soak.exe --seconds 3600
```

> Automation hooks: `ACNA_AUTOPLAY=1` starts the transport, `ACNA_TAB=n` opens a tab,
> `ACNA_CAPTURE_DIR` / `ACNA_EXPORT_DIR` relocate output, `ACNA_EXPORT_ON_START=<bars>` renders on
> launch. Normal launches start stopped.

---

## Compose and export (M5)

![Compose page](docs/editor-m5.png)

`RENDER COMPOSITION` bounces the current session offline on a background thread — faster than realtime,
with progress and cancellation. The result is a folder:

```
Documents/ACNA PLAITBOX/Exports/PLAITBOX_20261121_222146/
    MASTER/composition.wav      full mix at the session master gain
    STEMS/voice_01.wav …        per-voice stems (post level/pan, pre-master)
    MIDI/composition.mid        generated notes, one track per voice, 960 ppq
    LOOPS/loop_8bars.wav        loop excerpt for further work
    VARIATIONS/var_02.wav …     same settings, different seeds
    PROJECT/session.state       restorable snapshot of the session
    manifest.json               settings, sections, peak, note count
    README.txt                  pack layout
```

**Composition structure.** The render records the evolution controller's section timeline (Emergence,
Development, Climax, Drift, Return) and shows it under the export list, so a bounce documents the
shape it actually took.

**Determinism.** Given the same voices, intent, seed, tempo and settings, a render is sample-identical
within the same build — including the Plaits noise RNG, which is seeded per pass. This makes A/B
comparisons and seed variations meaningful.

**Options.** Bars (8–128), variations (1/2/4), WAV 32-bit float or 16-bit, stems, MIDI and loop on/off.
Exports are listed in the Compose page with one-click access to the folder.

---

## Chronicle: capture and musical memory (M4)

![Chronicle capture page](docs/editor-m4.png)

* **Rolling buffer** — disk-backed circular capture of the master, 30 s to 30 min, fixed RAM.
* **Moment capture** (`C`) — last N seconds as WAV + `.meta` + `.state`.
* **Continuous recording** — streams a `.part.wav`; an interrupted session is recovered on next
  launch.
* **Development branches** (`B`) — freeze audio + state and restore it later without touching the
  living session.
* **Auto moments** — conservative energy-surge detection.

---

## The generative engine

| Control | Effect |
| --- | --- |
| Key / Scale | Root and one of 10 scales |
| Density / Energy / Complexity | Event frequency, velocity/register, subdivision and ornament |
| Evolution / Stability | Mutation rate, and pull-back towards the original motif |
| Harmonic Drift / Swing | Root movement, off-beat delay |
| Arc / Structure / Memory | Long-form length, section behaviour, motif reprise |

Voices have independent pattern lengths (16, 12, 11, 15, 24, 28, 32, 64 steps), Euclidean layers,
motif lineage with generations, and role-appropriate material (drone, texture, bass, chord, melody,
lead, percussion, experimental). All events are sample-accurate.

### Keyboard

| Key | Action |
| --- | --- |
| `1` … `6` | Pages: Generate, Capture, Compose, Arrange, Mix, Export |
| `Space` | Play / pause |
| `C` / `B` | Capture moment / develop branch |
| `S` / `R` | New seed / randomise all |

---

## Verified results (this machine, Release, MSVC 19.44, x64)

```
16 voices, all models, continuous retriggering     11.7x realtime, 8.5% of one core
Soak, 120 s, 100 events/s                          14.1x, 0 dropped, 0.00 MB growth
Generative render, 90 s @ 96 BPM                   1,982 notes, 36 bars, section DRIFT
Offline export, 4 bars + 2 tail bars               12.00 s master, 263 MIDI notes
Export determinism (same seed, two passes)         identical peak (0.322133)
Plugin smoke export, 2 bars                        8.0 s master, 118 notes, stems + manifest
UI export, 16 bars                                 36.0 s, 957 notes
Chronicle, headless                                3.00 s buffered, 2.00 s moment, recovery OK
```

pluginval 1.x, strictness 10, VST3, Windows x64: **SUCCESS** (editor automation, state, background
thread state, parameter fuzzing).

### Listen

* `renders/generative_demo.wav` — 90 s of the autonomous engine
* `renders/ensemble_demo.wav` — the fixed-pattern M0 demo
* `Documents/ACNA PLAITBOX/Exports/…` — full export packages from the Compose page

---

## Known M5 limits

- WAV only: AIFF/FLAC/MP3 and MusicXML are not implemented yet.
- Stems are post-fader/pre-master and exclude the limiter, by design; there is no wet/dry split until
  effects exist.
- Arrangement is automatic (section timeline); manual scene editing and transition rules are M6.
- No in-app audition player for exports or captures.
- Project archives are folders with a manifest and session state, not a single `.acnap` ZIP yet.
- Per-voice parameters are still not host-automatable; master and generation parameters are.

---

## Repository layout

```
acna-plaitbox/
├── CMakeLists.txt                Engine, generator, capture, export, tools, tests + JUCE targets
├── README.md
├── THIRD_PARTY_NOTICES.md
├── docs/                         Console, capture and compose screenshots
├── Source/
│   ├── Core/                     Types, model catalog, SPSC queue, seqlock, WAV writer
│   ├── DSP/                      Plaits adapter, voices, mixer
│   ├── Generation/               Scales, intent, Euclidean rhythms, evolution, memory
│   ├── Capture/                  Chronicle rolling buffer, captures, recovery
│   ├── Export/                   Offline renderer and Standard MIDI File writer
│   └── Plugin/                   JUCE processor and console editor
├── Tools/                        generate, render_models, demo, bench, soak, plugin_smoke
├── Tests/dsp_tests.cpp           Engine, generator, memory, capture and export tests
└── third_party/eurorack/         Plaits + stmlib (MIT), patches documented
```

---

## Architecture notes

1. **Engine clock** — Plaits uses a 47872.34 Hz reference; the adapter renders 12-sample control blocks
   and resamples with a 24-tap windowed sinc. A4 = 440.00 Hz at every host rate.
2. **Float audio** — `Voice::RenderFloat` removes the hardware's 16-bit path; the plugin limiter owns
   overshoot.
3. **Sample-accurate timing** — events carry sample offsets; voices render segments between them.
4. **Lock-free boundary** — SPSC queues, seqlock parameter snapshots, atomics for telemetry.
5. **Capture and export are separate subsystems** — both are JUCE-free, headless-testable, and never
   run on the audio thread.
6. **The generator is independent of Plaits** — synthesis backends can be swapped without touching
   musical intelligence.

---

## Roadmap

| Milestone | Scope | Status |
| --- | --- | --- |
| M0 | Portable DSP, float path, resampler, lock-free boundary, verification, soak | **Complete** |
| M1 | JUCE standalone + VST3, editor, MIDI routing, state, automation, pluginval | **Complete** |
| M2 | Autonomous generator, patterns, motifs, sample-accurate scheduler, console UI | **Complete** |
| M3 | Evolution controller, sections, musical memory, randomisation | **Complete** |
| M4 | Chronicle capture, moments, branches, crash recovery | **Complete** |
| M5 | Offline composition, master/stems/MIDI/loops/variations, export packages | **Complete** |
| M6 | Arrangement editing, more formats, `.acnap` archive, optimisation, installers | Next |

---

## Licensing

**Plaits and stmlib** are MIT licensed by Emilie Gillet / Mutable Instruments. Notices are preserved in
`third_party/eurorack`, modifications are documented in
`third_party/eurorack/ACNA_MODIFICATIONS.md`, and full attribution is in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

**JUCE 9** is dual-licensed under AGPLv3 and the commercial JUCE licence. It is fetched at configure
time and not committed. Shipping a closed-source ACNA PLAITBOX requires a commercial JUCE licence;
shipping under AGPLv3 requires publishing the complete corresponding source.

PLAITBOX is an independent ACNA product. It is **not** an official Mutable Instruments product and
does not use Mutable Instruments trademarks. The licence for ACNA's own source code is not yet
declared in this repository.
