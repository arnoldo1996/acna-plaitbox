# ACNA PLAITBOX

**Autonomous generative music workstation — 16-voice Plaits-based synthesis engine.**

This repository contains the C++ engine, the JUCE standalone application and VST3 instrument, and
the offline verification tooling described in the ACNA PLAITBOX technical specification.

Current state: **M1 complete.** The engine runs inside a JUCE 9 standalone application and a VST3
instrument, with a playable 16-voice editor, MIDI routing, host automation of the master gain, and
plugin state save/restore. The VST3 passes pluginval at strictness 10 — including editor automation,
background-thread state and parameter fuzzing. All 16 product models are verified, the engine renders
at full float precision through a band-limited resampler, and the control/audio boundary is lock-free
(event queue + tear-free parameter snapshots). A 16-voice engine sustains roughly **12× realtime on
one core at 48 kHz**, with flat memory over long runs.

![ACNA PLAITBOX M1 editor](docs/editor-m1.png)

---

## What exists today

| Area | Status |
| --- | --- |
| Vendored Mutable Instruments Plaits DSP (portable subset) | Done |
| MSVC / CMake desktop portability patches | Done |
| `PlaitsAdapter` (engine ownership, parameter mapping, gate handling, resampling) | Done |
| Float output path (no 16-bit DAC quantisation) | Done |
| Kaiser-windowed sinc resampler, engine clock → host rate (8–384 kHz) | Done |
| `VoiceInstance` / `VoiceManager` (16 voices, pan, level, mute/solo, tails) | Done |
| Lock-free note event queue (SPSC) | Done |
| Tear-free parameter snapshots (seqlock) | Done |
| Model catalog (product model index → upstream engine slot) | Done |
| **JUCE 9 standalone application** | **Done** |
| **VST3 instrument, pluginval strictness 10** | **Done** |
| **16-voice editor: model, level, pan, mute/solo, drone mode** | **Done** |
| **MIDI routing (voice-per-channel or round robin), on-screen keyboard** | **Done** |
| **Plugin state save/restore, master gain automation, safety limiter** | **Done** |
| Offline WAV writer | Done |
| `acna_render_models` — per-model audio verification with pass/fail | Done |
| `acna_bench` — 16-voice realtime factor / CPU measurement | Done |
| `acna_demo` — reproducible 16-voice ensemble render | Done |
| `acna_soak` — long-duration stability / memory-growth test | Done |
| `acna_dsp_tests` — 3,192 headless checks running under CTest | Done |
| `acna_plugin_smoke` — headless processor/state/MIDI test | Done |
| Generative engine, Chronicle, export | Planned (M2–M5) |

---

## Quick start (Windows)

Requirements: Visual Studio 2022 (Desktop C++ workload) and CMake ≥ 3.22. JUCE 9.0.6 is fetched
automatically at configure time (pinned URL + SHA-256); there is nothing to install by hand.

```powershell
# Configure and build (engine + tools + standalone + VST3)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8

# Run the standalone application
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
# DSP suite + 20 s soak + headless plugin test
ctest --test-dir build -C Release --output-on-failure

# Verify every synthesis model and render WAVs to ./renders
build\Release\acna_render_models.exe renders 4

# Render a 60 s 16-voice ensemble demo
build\Release\acna_demo.exe renders\ensemble_demo.wav 60

# Measure the 16-voice engine (60 seconds of audio)
build\Release\acna_bench.exe 60

# Long-duration stability run (default: one hour of audio; 86400 for 24 h)
build\Release\acna_soak.exe --seconds 3600
```

macOS / Linux use the same commands with the default generator
(`cmake -S . -B build && cmake --build build -j`). The plugin formats are selected in
`CMakeLists.txt` (`FORMATS VST3 Standalone`); add `AU` for macOS builds.

---

## Verified results (this machine, Release, MSVC 19.44, x64)

All 16 models render audio with finite, in-range output:

```
#   model              bank   slot       peak        rms  status
0   Virtual Analogue   A         8     0.5281    0.09687  OK
1   Waveshaping        A         9     0.3299    0.07496  OK
2   FM                 A        10     0.5832    0.12123  OK
3   Grain / Formant    A        11     0.4130    0.07703  OK
4   Additive           A        12     0.7203    0.10555  OK
5   Wavetable          A        13     0.4564    0.05799  OK
6   Chord              A        14     0.6619    0.15830  OK
7   Speech             A        15     0.5317    0.05490  OK
8   Granular           B        16     0.6127    0.04822  OK
9   Filtered Noise     B        17     0.7098    0.10963  OK
10  Particle           B        18     0.4219    0.02047  OK
11  String             B        19     0.4009    0.02524  OK
12  Modal              B        20     0.9031    0.05775  OK
13  Bass Drum          B        21     0.6828    0.10133  OK
14  Snare Drum         B        22     0.4755    0.03797  OK
15  Hi-hat             B        23     0.5493    0.04436  OK
```

16 voices, all models, continuous retriggering:

```
Realtime factor  : 11.6x
One core usage   : 8.6 %
```

Soak run (120 s audio, 100 events/s, parameter and model changes every 250 ms):

```
Realtime factor  : 14.3x
Dropped events   : 0
Memory growth    : 0.01 MB after warm-up
Result           : PASS
```

Plugin validation (pluginval 1.x, strictness 10, VST3, Windows x64):

```
Open plugin (cold/warm) · Plugin info · Programs · Editor · Open editor whilst processing ·
Audio processing · Non-releasing audio processing · Plugin state · State restoration ·
Automation · Editor automation · Automatable parameters · Parameters · Background thread state ·
Parameter thread safety · Basic bus · Fuzz parameters      →  SUCCESS
```

There is still ample headroom for effects, modulation, capture and the generative engine, and the
resampler is the obvious place to buy more (see below). Numbers should be re-measured on each target
platform before publishing performance claims.

### Listen to it

`acna_demo` renders a reproducible 60-second ensemble using all 16 models, a pentatonic scale and a
simple stepped pattern generator (a placeholder for the M2 generative engine):

```
renders/ensemble_demo.wav   (48 kHz, stereo, 32-bit float)
```

---

## Using the M1 instrument

**Voices.** Each of the 16 cards is an independent Plaits instance: model selector, level, pan,
mute, solo and a `DRONE` switch. `DRONE` maps to `GateMode::Sustained`: the Plaits low-pass gate is
bypassed and the voice free-runs, which is what you want for pads, textures and drones. With `DRONE`
off, note-on edges trigger the internal decay envelope and LPG like the hardware.

**MIDI.**

* `ROUND ROBIN` (default) spreads incoming notes across all enabled voices, so a keyboard or a MIDI
  clip plays the whole ensemble as a polysynth.
* `VOICE PER CHANNEL` routes MIDI channel *n* to voice *n* — sixteen independent instruments in one
  plugin, one per channel.
* The on-screen keyboard feeds the same path as host MIDI, which makes the standalone app instantly
  playable.
* `PANIC` sends all-notes-off to every voice.

**Master.** Gain is a host-automatable parameter (−24…+6 dB, default −6 dB) followed by a safety
limiter. The engine is float and some models legitimately exceed unity, so the limiter protects the
host without touching the voices.

**State.** Plugin state stores the master parameter, MIDI mode, and the complete configuration and
mute/solo state of all 16 voices. It is versioned (`stateVersion`) for future migration.

### Known M1 limits

* Per-voice parameters are not host-automatable yet (master gain is). The audio-side update path is
  already lock-free, so exposing 16×N parameters is a mechanical change for M2/M6.
* No sequencer, arpeggiator or generative engine yet — that is M2.
* No multi-output bus layout; each voice is mixed to the stereo master.
* The editor is fixed-size (980×706) and not yet DPI-adaptive in layout beyond JUCE's scaling.
* The `Wavetable` and `Speech` models use their built-in fallback data (see engine notes below).

---

## Repository layout

```
acna-plaitbox/
├── CMakeLists.txt                Engine, tools, tests + JUCE plugin/standalone targets
├── README.md
├── THIRD_PARTY_NOTICES.md
├── docs/
│   └── editor-m1.png             M1 editor screenshot
├── Source/
│   ├── Core/
│   │   ├── Types.h               Voice roles, gate modes, VoiceConfig, model constants
│   │   ├── ModelCatalog.cpp      Product model index -> upstream engine slot
│   │   ├── SpscQueue.h           Lock-free single-producer/consumer ring buffer
│   │   ├── ParameterPublisher.h  Seqlock parameter snapshots for the audio thread
│   │   └── WavWriter.{h,cpp}     Dependency-free WAV writer (offline render / export)
│   ├── DSP/
│   │   ├── PlaitsAdapter.{h,cpp}   One Plaits instance: params, gate, clock, resampler
│   │   ├── VoiceInstance.{h,cpp}   Voice: event intake, parameters, level/pan, tails
│   │   └── VoiceManager.{h,cpp}    16 voices, mix, mute/solo, activity reporting
│   └── Plugin/
│       ├── PluginProcessor.{h,cpp} JUCE glue: MIDI routing, master stage, state
│       └── PluginEditor.{h,cpp}    16-voice editor, keyboard, meters
├── Tools/
│   ├── render_models/main.cpp   Per-model audio verification (exit code 1 on failure)
│   ├── demo/main.cpp            Reproducible 16-voice ensemble demo
│   ├── bench/main.cpp           16-voice offline benchmark
│   ├── soak/main.cpp            Long-duration stability and memory test
│   └── plugin_smoke/main.cpp    Headless processor / MIDI / state test
├── Tests/
│   └── dsp_tests.cpp            Headless engine test suite (CTest)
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
samples at 48000 puts every voice **4.6 cents sharp** — a defect a mastering engineer would hear.

The adapter renders 12-sample control blocks (the hardware's `kBlockSize`, which envelope timing is
calibrated for) and resamples from **47872.34 Hz** to the host rate with a 24-tap Kaiser-windowed
sinc kernel (256 fractional phases, cutoff follows the downsampling ratio so nothing aliases).
Measured A4 is 440.00 Hz at 44.1, 48, 96 and 192 kHz, covered by regression tests.

Cost: the resampler is currently the single largest CPU term (~24 MACs per engine channel per output
sample). If more headroom is needed, move resampling to the master bus, or run per-voice kernels
only for voices that have their own output bus.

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

### 4. Float output path

The hardware voice returns signed 16-bit frames (`Voice::Frame`) because that is what its DAC takes.
For the workstation, the adapter calls an added `Voice::RenderFloat` (`Voice::FloatFrame`) that runs
the identical synthesis, LPG and limiter but stops one step earlier: instead of quantising to int16,
it scales the same fixed-point-domain signal to float. No dither, no −96 dBFS quantisation floor, and
voices sum in full float precision.

Because the hardware path relies on `Clip16` for inter-sample peaks, individual models may exceed
0 dBFS on the float bus (Modal, for example). That is normal float-engine behaviour; the plugin's
master limiter owns that, not the voices.

### 5. User-wavetable / speech data lives in flash on the hardware

`plaits/user_data.h` reads a flash slot at `0x08007000`. Portable builds compile with `TEST`,
which replaces it with a null accessor: the Wavetable engine falls back to its internal wave
selection and the Speech engine uses its built-in SAM/naive synthesis paths. Both were verified
audible. Factory user-wavetable banks are a later content task.

### 6. Gate modes map to hardware behaviour

* `GateMode::Enveloped` → `trigger_patched = true`: rising gate edges retrigger the internal decay
  envelope and the low-pass gate. Correct for plucks, percussion, melodic lines.
* `GateMode::Sustained` → `trigger_patched = false`: the LPG is bypassed and the voice runs
  continuously. Because nothing in the DSP closes a bypassed gate, the voice layer owns the
  note-off ramp for drones (a 20 ms level fade), otherwise a drone would never stop.

Note the hardware delays triggers by ~1 ms; the voice layer enforces a 10 ms minimum gate.

### 7. The generative engine must not know about Plaits

`VoiceInstance` exposes only `noteOn` / `noteOff` / parameter updates. The sequencer, evolution
controller and MIDI input all target that surface, so additional synthesis backends can be added
behind it without touching musical intelligence — as required by the specification.

### 8. The plugin layer is thin on purpose

`PluginProcessor` converts MIDI to the same calls the offline tools use; it contains no synthesis
or routing logic beyond voice selection. That is why the whole engine is testable without a DAW
(`acna_dsp_tests`, `acna_soak`) and why the plugin glue has its own headless test
(`acna_plugin_smoke`) plus pluginval coverage.

---

## Threading

The control/audio boundary is lock-free:

| Direction | Mechanism |
| --- | --- |
| Control → audio (notes) | `SpscQueue<VoiceEvent, 64>` per voice, applied at block start |
| Control → audio (parameters) | `ParameterPublisher` seqlock; whole `DspParameters` snapshots |
| Audio → control (state) | atomics (`active`, `peak`, `gateOpen`, dropped-event counter) |

The audio thread never locks, allocates, touches disk or blocks. If the event queue is full the
producer is rejected and the drop is counted — the audio callback is never stalled. A two-thread
stress test asserts that parameter snapshots are never observed torn.

Still to do before M2: sample-accurate event timestamps (the queue currently applies events at block
boundaries) and per-voice host parameters.

---

## Roadmap

| Milestone | Scope | Status |
| --- | --- | --- |
| M0 | Portable DSP, adapter, voice manager, float path, resampler, lock-free boundary, verification, soak, licensing | **Complete** |
| M1 | JUCE standalone + VST3, editor, MIDI routing, plugin state, automation, pluginval | **Complete** |
| M2 | Groovebox sequencer, Euclidean/pattern generation, sample-accurate scheduler | Next |
| M3 | Musical memory, motif lineage, evolution controller, eternal mode | Planned |
| M4 | Chronicle capture, rolling buffer, bookmarks, frozen branches | Planned |
| M5 | Arrangement, MIDI/stem/audio export, sample packs, project archives | Planned |
| M6 | Optimisation, cross-platform, host compatibility, installers | Planned |

---

## Licensing

**Plaits and stmlib** are MIT licensed by Emilie Gillet / Mutable Instruments. The original copyright
notices are preserved in `third_party/eurorack`, every local modification is documented in
`third_party/eurorack/ACNA_MODIFICATIONS.md`, and full attribution is in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

**JUCE 9** is dual-licensed under AGPLv3 and the commercial JUCE licence. It is fetched at configure
time and not committed to this repository. Shipping a closed-source ACNA PLAITBOX requires a JUCE
commercial licence; shipping under AGPLv3 requires publishing the complete corresponding source.
This decision has product and legal consequences and should be made deliberately — see the JUCE
licensing FAQ.

PLAITBOX is an independent ACNA product. It is **not** an official Mutable Instruments product and
does not use Mutable Instruments trademarks. The licence for ACNA's own source code is not yet
declared in this repository.
