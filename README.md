# ACNA PLAITBOX

**Autonomous generative music workstation â€” 16-voice Plaits-based synthesis engine.**

This repository contains the C++ engine, offline verification tooling and (as it lands) the
standalone / VST3 front ends described in the ACNA PLAITBOX technical specification.

Current state: **M0 complete and hardened.** The portable Plaits DSP is integrated behind an
ACNA-owned adapter, all 16 product models are verified, the engine renders at full float precision
through a band-limited resampler, and the control/audio boundary is lock-free (event queue +
tear-free parameter snapshots). A 16-voice engine sustains roughly **12Ã— realtime on one core at
48 kHz**, with flat memory over long runs.

---

## What exists today

| Area | Status |
| --- | --- |
| Vendored Mutable Instruments Plaits DSP (portable subset) | Done |
| MSVC / CMake desktop portability patches | Done |
| `PlaitsAdapter` (engine ownership, parameter mapping, gate handling, resampling) | Done |
| Float output path (no 16-bit DAC quantisation) | Done |
| Kaiser-windowed sinc resampler, engine clock â†’ host rate (8â€“384 kHz) | Done |
| `VoiceInstance` / `VoiceManager` (16 voices, pan, level, mute/solo, tails) | Done |
| Lock-free note event queue (SPSC) | Done |
| Tear-free parameter snapshots (seqlock) | Done |
| Model catalog (product model index â†’ upstream engine slot) | Done |
| Offline WAV writer | Done |
| `acna_render_models` â€” per-model audio verification with pass/fail | Done |
| `acna_bench` â€” 16-voice realtime factor / CPU measurement | Done |
| `acna_demo` â€” reproducible 16-voice ensemble render | Done |
| `acna_soak` â€” long-duration stability / memory-growth test | Done |
| `acna_dsp_tests` â€” 3,189 headless checks running under CTest | Done |
| JUCE standalone application | Next |
| VST3 plugin target | Next |
| Generative engine, Chronicle, export | Planned (M2â€“M5) |

---

## Quick start (Windows)

Requirements: Visual Studio 2022 (Desktop C++ workload) and CMake â‰¥ 3.22.

```powershell
# Configure and build
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8

# Test (DSP suite + 20 s soak)
ctest --test-dir build -C Release --output-on-failure

# Verify every synthesis model and render WAVs to ./renders
build\Release\acna_render_models.exe renders 4

# Render a 60 s 16-voice ensemble demo (listenable M0 proof of concept)
build\Release\acna_demo.exe renders\ensemble_demo.wav 60

# Measure the 16-voice engine (60 seconds of audio)
build\Release\acna_bench.exe 60

# Long-duration stability run (default: one hour of audio; use 86400 for 24 h)
build\Release\acna_soak.exe --seconds 3600
```

macOS / Linux use the same commands with the default generator
(`cmake -S . -B build && cmake --build build -j`).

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

## Repository layout

```
acna-plaitbox/
â”œâ”€â”€ CMakeLists.txt
â”œâ”€â”€ README.md
â”œâ”€â”€ THIRD_PARTY_NOTICES.md
â”œâ”€â”€ Source/
â”‚   â”œâ”€â”€ Core/
â”‚   â”‚   â”œâ”€â”€ Types.h               Voice roles, gate modes, VoiceConfig, model constants
â”‚   â”‚   â”œâ”€â”€ ModelCatalog.cpp      Product model index -> upstream engine slot
â”‚   â”‚   â”œâ”€â”€ SpscQueue.h           Lock-free single-producer/consumer ring buffer
â”‚   â”‚   â”œâ”€â”€ ParameterPublisher.h  Seqlock parameter snapshots for the audio thread
â”‚   â”‚   â””â”€â”€ WavWriter.{h,cpp}     Dependency-free WAV writer (offline render / export)
â”‚   â””â”€â”€ DSP/
â”‚       â”œâ”€â”€ PlaitsAdapter.{h,cpp}   One Plaits instance: params, gate, clock, resampler
â”‚       â”œâ”€â”€ VoiceInstance.{h,cpp}   Voice: event intake, parameters, level/pan, tails
â”‚       â””â”€â”€ VoiceManager.{h,cpp}    16 voices, mix, mute/solo, activity reporting
â”œâ”€â”€ Tools/
â”‚   â”œâ”€â”€ render_models/main.cpp   Per-model audio verification (exit code 1 on failure)
â”‚   â”œâ”€â”€ demo/main.cpp            Reproducible 16-voice ensemble demo
â”‚   â”œâ”€â”€ bench/main.cpp           16-voice offline benchmark
â”‚   â””â”€â”€ soak/main.cpp            Long-duration stability and memory test
â”œâ”€â”€ Tests/
â”‚   â””â”€â”€ dsp_tests.cpp            Headless test suite (CTest)
â””â”€â”€ third_party/
    â””â”€â”€ eurorack/                Mutable Instruments plaits + stmlib (sparse checkout, MIT)
        â””â”€â”€ ACNA_MODIFICATIONS.md
```

---

## Architecture notes that constrain everything else

These were discovered while porting the firmware DSP and are load-bearing decisions.

### 1. The Plaits engine clock is not quite 48 kHz

`plaits/dsp/dsp.h` compiles the engine for 48 kHz (`kSampleRate`), but its pitch reference is derived
from the hardware's real IÂ²S frame clock, `kCorrectedSampleRate = 47872.34 Hz`. Consuming engine
samples at 48000 puts every voice **4.6 cents sharp** â€” a defect a mastering engineer would hear.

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
normalised 0..1 value â€” the firmware UI increments it directly).

### 4. Float output path

The hardware voice returns signed 16-bit frames (`Voice::Frame`) because that is what its DAC takes.
For the workstation, the adapter calls an added `Voice::RenderFloat` (`Voice::FloatFrame`) that runs
the identical synthesis, LPG and limiter but stops one step earlier: instead of quantising to int16,
it scales the same fixed-point-domain signal to float. No dither, no âˆ’96 dBFS quantisation floor, and
voices sum in full float precision.

Because the hardware path relies on `Clip16` for inter-sample peaks, individual models may exceed
0 dBFS on the float bus (Modal, for example). That is normal float-engine behaviour; the master gain
stage will own that, not the voices.

### 5. User-wavetable / speech data lives in flash on the hardware

`plaits/user_data.h` reads a flash slot at `0x08007000`. Portable builds compile with `TEST`,
which replaces it with a null accessor: the Wavetable engine falls back to its internal wave
selection and the Speech engine uses its built-in SAM/naive synthesis paths. Both were verified
audible. Factory user-wavetable banks are a later content task.

### 6. Gate modes map to hardware behaviour

* `GateMode::Enveloped` â†’ `trigger_patched = true`: rising gate edges retrigger the internal decay
  envelope and the low-pass gate. Correct for plucks, percussion, melodic lines.
* `GateMode::Sustained` â†’ `trigger_patched = false`: the LPG is bypassed and the voice runs
  continuously. Correct for drones and textures.

Note the hardware delays triggers by ~1 ms; the voice layer enforces a 10 ms minimum gate.

### 7. The generative engine must not know about Plaits

`VoiceInstance` exposes only `noteOn` / `noteOff` / parameter updates. The sequencer, evolution
controller and MIDI input all target that surface, so additional synthesis backends can be added
behind it without touching musical intelligence â€” as required by the specification.

---

## Threading

The control/audio boundary is now lock-free:

| Direction | Mechanism |
| --- | --- |
| Control â†’ audio (notes) | `SpscQueue<VoiceEvent, 64>` per voice, applied at block start |
| Control â†’ audio (parameters) | `ParameterPublisher` seqlock; whole `DspParameters` snapshots |
| Audio â†’ control (state) | atomics (`active`, `peak`, `gateOpen`, dropped-event counter) |

The audio thread never locks, allocates, touches disk or blocks. If the event queue is full the
producer is rejected and the drop is counted â€” the audio callback is never stalled. A two-thread
stress test asserts that parameter snapshots are never observed torn.

Still to do before the plugin target: sample-accurate event timestamps (the queue currently applies
events at block boundaries), and an allocation audit of `prepare()` paths.

---

## Roadmap

| Milestone | Scope | Status |
| --- | --- | --- |
| M0 | Portable DSP, adapter, voice manager, float path, resampler, lock-free boundary, verification, soak, licensing | **Complete** |
| M1 | JUCE standalone + VST3 targets, real-time audio device, plugin state, presets | Next |
| M2 | Groovebox sequencer, Euclidean/pattern generation, sample-accurate scheduler | Planned |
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
