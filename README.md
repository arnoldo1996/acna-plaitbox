# ACNA PLAITBOX

**Autonomous generative music workstation — 16-voice Plaits-based synthesis engine.**

This repository contains the C++ engine, the autonomous generation system with long-form evolution and
musical memory, the Chronicle capture subsystem, the offline composition/export pipeline, the JUCE
standalone application and VST3 instrument, and the verification tooling described in the ACNA
PLAITBOX technical specification.

Current state: **M6 complete — 1.0 feature set.** The instrument composes over hours, remembers its
material, captures itself, renders finished work, and can be arranged by hand and archived as a
project. It ships as a standalone application and VST3, packaged as a versioned ZIP, and passes
pluginval at strictness 10.

![ACNA PLAITBOX console](docs/editor-m3.png)

---

## What exists today

| Area | Status |
| --- | --- |
| Vendored Mutable Instruments Plaits DSP (portable subset) | Done |
| Float output path, band-limited sinc resampler, exact 440 Hz tuning | Done |
| 16 independent voices with pan, level, mute/solo and tail retirement | Done |
| Lock-free event queue + tear-free parameter snapshots | Done |
| Autonomous generation (intent, Euclidean patterns, motifs, evolution) | Done |
| Sample-accurate event scheduling | Done |
| Musical memory (motif lineage, generations, reprise) | Done |
| Randomisation (per voice, ensemble + seed) | Done |
| Chronicle: rolling buffer, moments, branches, crash recovery | Done |
| Offline render: master, stems, MIDI, loops, seed variations | Done |
| **M6: arrangement editor (scene list, loop, live + export)** | **Done** |
| **M6: AIFF export** | **Done** |
| **M6: `.acnap` project archive (ZIP, save/load)** | **Done** |
| **M6: optimisation (aux fast path, +5% realtime)** | **Done** |
| **M6: release packaging target (versioned ZIP)** | **Done** |
| **Windows installer (NSIS): app + VST3 + shortcut + uninstaller** | **Done** |
| Console UI: Generate, Capture, Compose, Arrange pages | Done |
| Host automation for every generation parameter | Done |
| JUCE 9 standalone + VST3, pluginval strictness 10 | Done |
| FLAC / MP3 / MusicXML, installers, signing | Post-1.0 |

---

## Quick start (Windows)

Requirements: Visual Studio 2022 (Desktop C++ workload) and CMake ≥ 3.22. JUCE 9.0.6 is fetched
automatically at configure time (pinned URL + SHA-256).

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8
ctest --test-dir build -C Release --output-on-failure

# Run
build\AcnaPlaitbox_artefacts\Release\Standalone\ACNA PLAITBOX.exe
build\AcnaPlaitbox_artefacts\Release\VST3\ACNA PLAITBOX.vst3

# Package (standalone + VST3 + docs into a versioned ZIP)
cmake --build build --config Release --target acna_package
```

DSP-only build (no JUCE download): add `-DACNA_BUILD_PLUGIN=OFF`.

### Windows installer

Requires [NSIS](https://nsis.sourceforge.io/) (`winget install NSIS.NSIS`).

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target AcnaPlaitbox_Standalone -j 8
cmake --build build --config Release --target acna_installer_stage
cpack --config build/CPackConfig.cmake -C Release -G NSIS
```

Result: **`build/ACNA-PLAITBOX-0.6.0-win64.exe`** (≈19 MB). It installs:

| Destination | Contents |
| --- | --- |
| `C:\Program Files\ACNA PLAITBOX\` | `ACNA PLAITBOX.exe` (standalone), README, notices |
| `C:\Program Files\Common Files\VST3\ACNA PLAITBOX.vst3` | the VST3 instrument |
| Start menu | `ACNA PLAITBOX` shortcut |

The installer requests administrator rights (for the shared VST3 folder) and registers an uninstaller.
It is not code-signed yet, so Windows SmartScreen will warn on first run.

> Automation hooks: `ACNA_AUTOPLAY=1`, `ACNA_TAB=n`, `ACNA_CAPTURE_DIR`, `ACNA_EXPORT_DIR`,
> `ACNA_EXPORT_ON_START=<bars>`.

---

## Arrangement (M6)

![Arrange page](docs/editor-m6.png)

The Arrange page overrides the autonomous section walk with an explicit scene list:

* add/remove scenes, choose the section type (Emergence, Development, Climax, Drift, Return) and a
  length (4–32 bars) per scene;
* enable/disable the arrangement and loop it;
* the timeline shows the proportional scene layout and a playhead for the current scene;
* the arrangement drives both live playback and offline exports, and is saved with the plugin state
  and inside `.acnap` archives.

With the arrangement off, the evolution controller keeps choosing sections itself (M3 behaviour).

---

## Compose and export (M5)

![Compose page](docs/editor-m5.png)

`RENDER COMPOSITION` bounces offline, faster than realtime, with progress and cancel:

```
Exports/PLAITBOX_…/
    MASTER/composition.wav|aiff    full mix at the session master gain
    STEMS/voice_01.wav …           per-voice stems (post level/pan, pre-master)
    MIDI/composition.mid           generated notes, one track per voice, 960 ppq
    LOOPS/loop_8bars.wav
    VARIATIONS/var_02.wav …        same settings, different seeds
    PROJECT/session.state
    manifest.json  README.txt
```

Formats: WAV 32-bit float, WAV 16-bit, AIFF 16-bit. Exports are deterministic for a given session
(including the Plaits noise RNG, seeded per pass).

**Projects.** `SAVE PROJECT` / `LOAD PROJECT` write and restore `.acnap` archives — a store-only ZIP
containing `manifest.json`, `voices.json` and the complete session state. Load restores voices,
generation settings, arrangement and seed, and stops the transport.

---

## Chronicle (M4)

* Rolling disk buffer (30 s – 30 min), moments (`C`), continuous recording with crash recovery,
  branches (`B`), conservative auto-moment detection, capture list with load/reveal/delete.

---

## The generative engine

| Control | Effect |
| --- | --- |
| Key / Scale | Root and one of 10 scales |
| Density / Energy / Complexity | Event frequency, velocity/register, subdivision |
| Evolution / Stability | Mutation rate, pull-back towards the original |
| Harmonic Drift / Swing | Root movement, off-beat delay |
| Arc / Structure / Memory | Long-form length, section behaviour, motif reprise |

Voices keep independent pattern lengths (16, 12, 11, 15, 24, 28, 32, 64), Euclidean layers, motif
lineage with generations, and role-appropriate material.

### Keyboard

`1`…`6` pages · `Space` play/pause · `C`/`B` capture/branch · `S`/`R` seed/randomise

---

## Verified results (Release, MSVC 19.44, x64)

```
16 voices, all models, continuous retriggering     12.3x realtime, 8.1% of one core
Soak, 120 s, 100 events/s                          14.1x, 0 dropped, 0.00 MB growth
Generative render, 90 s @ 96 BPM                   1,982 notes, 36 bars
Export (4 bars + tail)                             12.00 s master, 263 notes, deterministic
Arrangement test                                   6 bars, scene 1 → scene 2, sections follow
AIFF + `.acnap` archive tests                      FORM/AIFF header, 372-byte archive round-trip
Chronicle test                                     2.00 s moment + state, crash recovery
CTest                                              3/3 (3,392 checks, soak, plugin smoke)
pluginval strictness 10 (VST3)                     SUCCESS
Release package                                    ACNA-PLAITBOX-0.6.0-Release.zip (5.4 MB)
```

---

## Known limits (post-1.0 backlog)

- WAV/AIFF only; FLAC, MP3 and MusicXML are not implemented.
- Stems are post-fader/pre-master with no wet/dry split (no effects yet to split).
- Scenes are section-based arrangements; arbitrary pattern clip editing is not implemented.
- No in-app audition player for captures or exports.
- `.acnap` is a store-only ZIP of state and metadata; captured audio is not embedded yet.
- The Windows installer is unsigned (no code-signing certificate), so SmartScreen warns on first run.
- No macOS/Linux installer yet; the build produces app bundles/binaries on those platforms.
- Per-voice parameters are not host-automatable (master and generation parameters are).

---

## Repository layout

```
acna-plaitbox/
├── CMakeLists.txt                Engine, generator, capture, export, tools, tests, packaging
├── README.md  THIRD_PARTY_NOTICES.md
├── docs/                         Console, capture, compose and arrange screenshots
├── Source/
│   ├── Core/                     Types, catalog, SPSC, seqlock, WAV/AIFF writers, ZIP
│   ├── DSP/                      Plaits adapter, voices, mixer
│   ├── Generation/               Intent, scales, Euclidean, evolution, memory, arrangement
│   ├── Capture/                  Chronicle
│   ├── Export/                   Offline renderer, MIDI writer, project archive
│   └── Plugin/                   JUCE processor and console editor
├── Tools/                        generate, render_models, demo, bench, soak, plugin_smoke
├── Tests/dsp_tests.cpp           Engine, generator, memory, capture, export, arrangement, archive
└── third_party/eurorack/         Plaits + stmlib (MIT), patches documented
```

---

## Architecture notes

1. **Engine clock** — Plaits uses a 47872.34 Hz reference; the adapter renders 12-sample control blocks
   and resamples with a 24-tap windowed sinc. A4 = 440.00 Hz at every host rate.
2. **Float audio** — `Voice::RenderFloat` removes the hardware's 16-bit path; the plugin limiter owns
   overshoot.
3. **Sample-accurate timing** — events carry sample offsets; voices render segments between them.
4. **Lock-free boundary** — SPSC queues, seqlock parameter snapshots, atomics for telemetry. The audio
   thread never locks, allocates or blocks.
5. **Voices without aux sends skip the second resampler pass**, which is where the M6 optimisation win
   comes from.
6. **Capture, export and projects are separate subsystems** — all JUCE-free, headless-tested, off the
   audio thread.
7. **The generator is independent of Plaits**, so synthesis backends can be swapped without touching
   musical intelligence.

---

## Roadmap

| Milestone | Scope | Status |
| --- | --- | --- |
| M0 | DSP, float path, resampler, lock-free boundary, verification | **Complete** |
| M1 | JUCE standalone + VST3, editor, MIDI, state, automation, pluginval | **Complete** |
| M2 | Autonomous generator, patterns, motifs, scheduler, console UI | **Complete** |
| M3 | Evolution controller, sections, musical memory, randomisation | **Complete** |
| M4 | Chronicle capture, moments, branches, crash recovery | **Complete** |
| M5 | Offline composition, master/stems/MIDI/loops/variations | **Complete** |
| M6 | Arrangement editing, AIFF, `.acnap` archives, optimisation, packaging | **Complete** |
| Post-1.0 | FLAC/MP3/MusicXML, effects and wet stems, clip editing, installers | Backlog |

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
