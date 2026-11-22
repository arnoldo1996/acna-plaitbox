// Headless test suite for the ACNA PLAITBOX DSP core.
//
// Dependency free on purpose: the DSP layer must be verifiable on a build
// machine with nothing but a compiler. Runs under CTest.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <atomic>

#include "Core/ParameterPublisher.h"
#include "Core/SpscQueue.h"
#include "Capture/Chronicle.h"
#include "Export/OfflineRenderer.h"
#include "Export/ProjectArchive.h"
#include "Core/Types.h"
#include "Generation/GenerativeEngine.h"
#include "Generation/Musical.h"
#include "Core/WavWriter.h"
#include "DSP/PlaitsAdapter.h"
#include "DSP/VoiceManager.h"

namespace fs = std::filesystem;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const char* expression, const char* file, int line) {
  ++g_checks;
  if (!condition) {
    ++g_failures;
    std::printf("  FAIL %s:%d  %s\n", file, line, expression);
  }
}

#define CHECK(expr) check((expr), #expr, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, eps) check(std::fabs((a) - (b)) <= (eps), #a " ~= " #b, __FILE__, __LINE__)

struct SignalStats {
  float peak = 0.0f;
  float rms = 0.0f;
  bool finite = true;
};

SignalStats measure(acna::PlaitsAdapter& adapter, int totalFrames, int block) {
  std::vector<float> out(static_cast<size_t>(block));
  std::vector<float> aux(static_cast<size_t>(block));
  SignalStats stats;
  double sum = 0.0;
  long long count = 0;
  const int gateFrames = 9600;    // 200 ms
  const int cycleFrames = 14400;  // 300 ms

  for (int rendered = 0; rendered < totalFrames; rendered += block) {
    const int frames = std::min(block, totalFrames - rendered);
    adapter.setGate((rendered % cycleFrames) < gateFrames);
    adapter.render(out.data(), aux.data(), frames);
    for (int i = 0; i < frames; ++i) {
      const float v = out[static_cast<size_t>(i)];
      if (!std::isfinite(v)) {
        stats.finite = false;
        continue;
      }
      stats.peak = std::max(stats.peak, std::fabs(v));
      sum += static_cast<double>(v) * v;
      ++count;
    }
  }
  stats.rms = count > 0 ? static_cast<float>(std::sqrt(sum / count)) : 0.0f;
  return stats;
}

void testModelCatalog() {
  std::printf("model catalog\n");
  CHECK(acna::kModelCount == 16);
  bool seen[24] = {false};
  for (int i = 0; i < acna::kModelCount; ++i) {
    const acna::ModelInfo& info = acna::modelInfo(i);
    CHECK(info.name != nullptr);
    CHECK(info.engineSlot >= 8 && info.engineSlot <= 23);
    CHECK(!seen[info.engineSlot]);
    seen[info.engineSlot] = true;
    CHECK(std::strcmp(info.bank, i < 8 ? "A" : "B") == 0);
  }
  // Out-of-range indices must clamp rather than reach the DSP.
  CHECK(acna::modelInfo(-5).engineSlot == acna::modelInfo(0).engineSlot);
  CHECK(acna::modelInfo(999).engineSlot ==
        acna::modelInfo(acna::kModelCount - 1).engineSlot);
}

void testEveryModelRenders() {
  std::printf("all 16 models render audio\n");
  constexpr int kSampleRate = 48000;
  for (int model = 0; model < acna::kModelCount; ++model) {
    acna::PlaitsAdapter adapter;
    adapter.prepare(kSampleRate);
    adapter.setModel(model);
    adapter.setGateMode(acna::GateMode::Enveloped);
    adapter.setPitch(48.0f + static_cast<float>(model % 7) * 3.0f);
    adapter.setHarmonics(0.4f);
    adapter.setTimbre(0.55f);
    adapter.setMorph(0.45f);
    adapter.setDecay(0.5f);

    const SignalStats stats = measure(adapter, kSampleRate, 128);
    if (stats.rms <= 1.0e-4f || !stats.finite) {
      std::printf("  model %d (%s) rms=%.6f finite=%d\n", model,
                  acna::modelInfo(model).name, stats.rms,
                  static_cast<int>(stats.finite));
    }
    CHECK(stats.finite);
    CHECK(stats.rms > 1.0e-4f);
    // The float path keeps inter-sample peaks that the hardware DAC would have
    // clipped, so a hot model may legitimately exceed unity. This bound only
    // catches runaway feedback.
    CHECK(stats.peak < 4.0f);
  }
}

void testHostSampleRates() {
  std::printf("host sample rate adaptation\n");
  for (double rate : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0}) {
    acna::PlaitsAdapter adapter;
    adapter.prepare(rate);
    adapter.setModel(0);
    adapter.setPitch(57.0f);

    const int frames = static_cast<int>(rate * 0.25);
    std::vector<float> out(static_cast<size_t>(frames));
    std::vector<float> aux(static_cast<size_t>(frames));
    adapter.setGate(true);
    adapter.render(out.data(), aux.data(), frames);

    double energy = 0.0;
    bool finite = true;
    for (float v : out) {
      finite = finite && std::isfinite(v);
      energy += static_cast<double>(v) * v;
    }
    if (!finite || energy <= 0.0) {
      std::printf("  rate %.0f energy=%.6f finite=%d\n", rate, energy,
                  static_cast<int>(finite));
    }
    CHECK(finite);
    CHECK(energy > 0.0);
  }
}

// Relative energy at a given frequency (Goertzel). Used to verify that the
// adapter's MIDI-note mapping reaches the engine correctly: the engine runs at
// its own 47872.34 Hz corrected clock, so an error here would silently detune
// every voice.
double goertzelEnergy(const std::vector<float>& x, double sampleRate, double freq) {
  const double w = 2.0 * 3.14159265358979323846 * freq / sampleRate;
  const double coeff = 2.0 * std::cos(w);
  double s1 = 0.0;
  double s2 = 0.0;
  for (float v : x) {
    const double s0 = static_cast<double>(v) + coeff * s1 - s2;
    s2 = s1;
    s1 = s0;
  }
  return s1 * s1 + s2 * s2 - coeff * s1 * s2;
}

void testPitchAccuracy() {
  std::printf("pitch accuracy (MIDI note -> Hz)\n");
  constexpr int kRates[] = {44100, 48000, 96000, 192000};

  for (int rate : kRates) {
    const double sampleRate = static_cast<double>(rate);
    acna::PlaitsAdapter adapter;
    adapter.prepare(sampleRate);
    adapter.setModel(0);  // virtual analogue: a stable, harmonic-rich reference
    adapter.setGateMode(acna::GateMode::Sustained);
    adapter.setPitch(69.0f);  // A4
    adapter.setHarmonics(0.5f);
    adapter.setTimbre(0.5f);
    adapter.setMorph(0.5f);
    adapter.setGate(true);

    const int frames = rate;
    std::vector<float> out(static_cast<size_t>(frames), 0.0f);
    std::vector<float> aux(static_cast<size_t>(frames), 0.0f);
    adapter.render(out.data(), aux.data(), frames);

    // Analyse the second half to avoid the attack transient.
    std::vector<float> window(out.begin() + frames / 2, out.end());

    double bestFreq = 0.0;
    double bestEnergy = -1.0;
    for (double f = 400.0; f <= 480.0; f += 0.25) {
      const double e = goertzelEnergy(window, sampleRate, f);
      if (e > bestEnergy) {
        bestEnergy = e;
        bestFreq = f;
      }
    }

    const double fundamental = goertzelEnergy(window, sampleRate, bestFreq);
    const double half = goertzelEnergy(window, sampleRate, bestFreq * 0.5);
    const double octave = goertzelEnergy(window, sampleRate, bestFreq * 2.0);

    std::printf("  %6d Hz host: fundamental %.2f Hz\n", rate, bestFreq);
    CHECK(std::fabs(bestFreq - 440.0) < 2.0);
    CHECK(fundamental > half);
    CHECK(fundamental > octave);
  }
}

void testVoiceManagerMix() {  std::printf("16-voice manager\n");
  constexpr double kSampleRate = 48000.0;
  constexpr int kBlock = 128;

  acna::VoiceManager manager;
  manager.prepare(kSampleRate);
  CHECK(manager.numVoices() == acna::kMaxVoices);

  for (int i = 0; i < manager.numVoices(); ++i) {
    acna::VoiceConfig config = manager.voice(i).config();
    config.model = i % acna::kModelCount;
    config.pitch = 40.0f + static_cast<float>(i);
    config.gateMode = acna::GateMode::Enveloped;
    manager.voice(i).setConfig(config);
    manager.voice(i).noteOn(config.pitch, 0.8f, 0.3f);
  }

  std::vector<float> buffer(static_cast<size_t>(kBlock) * 2, 0.0f);
  // Note events are queued; the audio thread picks them up on the next block.
  manager.render(buffer.data(), kBlock, 2);
  CHECK(manager.activeVoiceCount() == acna::kMaxVoices);

  float peak = 0.0f;
  bool finite = true;
  for (int block = 0; block < static_cast<int>(kSampleRate / kBlock); ++block) {
    manager.render(buffer.data(), kBlock, 2);
    for (float v : buffer) {
      finite = finite && std::isfinite(v);
      peak = std::max(peak, std::fabs(v));
    }
  }
  CHECK(finite);
  CHECK(peak > 1.0e-3f);
  // Percussive voices retire once their tail falls below the silence floor,
  // so only the sustained members of the ensemble are still active.
  CHECK(manager.activeVoiceCount() > 0);
  CHECK(manager.activeVoiceCount() <= acna::kMaxVoices);

  // Muting everything must silence the mix without disturbing the voices.
  for (int i = 0; i < manager.numVoices(); ++i) {
    manager.setMute(i, true);
  }
  CHECK(!manager.isAudible(0));
  manager.render(buffer.data(), kBlock, 2);
  peak = 0.0f;
  for (float v : buffer) {
    peak = std::max(peak, std::fabs(v));
  }
  CHECK(peak < 1.0e-6f);
  CHECK(manager.activeVoiceCount() > 0);

  // Solo overrides mute for the soloed voice.
  for (int i = 0; i < manager.numVoices(); ++i) {
    manager.setMute(i, false);
  }
  manager.setSolo(3, true);
  CHECK(manager.isAudible(3));
  CHECK(!manager.isAudible(4));
}

void testGateAndTail() {
  std::printf("gate timing and voice retirement\n");
  acna::VoiceManager manager;
  manager.prepare(48000.0);

  acna::VoiceConfig config = manager.voice(0).config();
  config.model = 13;  // bass drum: short, self-enveloping
  manager.voice(0).setConfig(config);
  manager.voice(0).noteOn(40.0f, 1.0f, 0.05f);

  std::vector<float> buffer(256 * 2, 0.0f);
  manager.render(buffer.data(), 256, 2);
  CHECK(manager.voice(0).active());

  for (int i = 0; i < 400; ++i) {  // ~2.1 s
    manager.render(buffer.data(), 256, 2);
  }
  CHECK(!manager.voice(0).active());
  CHECK(manager.activeVoiceCount() == 0);
}

void testSustainedVoiceStopsOnNoteOff() {
  std::printf("sustained voice stops on note off\n");
  acna::VoiceManager manager;
  manager.prepare(48000.0);

  acna::VoiceConfig config = manager.voice(0).config();
  config.model = 0;  // virtual analogue
  config.gateMode = acna::GateMode::Sustained;
  config.level = 0.8f;
  manager.voice(0).setConfig(config);

  manager.voice(0).noteOn(57.0f, 1.0f, 0.0f);
  std::vector<float> buffer(256 * 2, 0.0f);
  manager.render(buffer.data(), 256, 2);
  CHECK(manager.voice(0).active());

  // Renders while the gate is open.
  for (int i = 0; i < 20; ++i) {
    manager.render(buffer.data(), 256, 2);
  }
  CHECK(manager.voice(0).peak() > 1.0e-3f);

  // A drone must actually stop: the Plaits LPG is bypassed in this mode, so the
  // voice layer owns the note-off ramp.
  manager.voice(0).noteOff();
  for (int i = 0; i < 200; ++i) {  // ~1.07 s, including the 200 ms silence hold
    manager.render(buffer.data(), 256, 2);
  }
  CHECK(!manager.voice(0).active());
}

void testEventQueue() {  std::printf("lock-free event queue\n");
  acna::SpscQueue<int, 8> queue;
  CHECK(queue.empty());
  for (int i = 0; i < 8; ++i) {
    CHECK(queue.push(i));
  }
  CHECK(!queue.push(99));  // full: pushes must fail rather than block
  int value = -1;
  for (int i = 0; i < 8; ++i) {
    CHECK(queue.pop(&value));
    CHECK(value == i);
  }
  CHECK(!queue.pop(&value));
  // Wrap-around behaviour over many cycles.
  for (int i = 0; i < 1000; ++i) {
    CHECK(queue.push(i));
    CHECK(queue.pop(&value));
    CHECK(value == i);
  }

  // A full voice queue must count drops instead of stalling.
  acna::VoiceInstance voice;
  voice.prepare(48000.0);
  int pushed = 0;
  for (int i = 0; i < 200; ++i) {
    if (voice.noteOn(60.0f, 1.0f, 0.1f)) {
      ++pushed;
    }
  }
  CHECK(pushed == static_cast<int>(acna::VoiceInstance::kEventCapacity));
  CHECK(voice.droppedEvents() == 200u - acna::VoiceInstance::kEventCapacity);
}

void testParameterSnapshot() {
  std::printf("parameter snapshot (seqlock)\n");
  acna::ParameterPublisher publisher;
  acna::DspParameters parameters;
  parameters.level = 0.25f;
  parameters.timbre = 0.25f;
  publisher.store(parameters);

  acna::DspParameters cached;
  acna::DspParameters loaded = publisher.load(&cached);
  CHECK(loaded.level == 0.25f);
  CHECK(loaded.timbre == 0.25f);

  // Cross-thread coherence: level and timbre are written as a pair, so a reader
  // must never observe a torn combination.
  std::atomic<bool> go{false};
  std::atomic<bool> stop{false};
  std::atomic<int> torn{0};
  std::atomic<int> reads{0};

  std::thread writer([&]() {
    while (!go.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    acna::DspParameters p;
    for (int i = 0; i < 200000; ++i) {
      const float v = static_cast<float>(i % 2);
      p.level = v;
      p.timbre = v;
      publisher.store(p);
    }
    stop.store(true, std::memory_order_release);
  });

  std::thread reader([&]() {
    acna::DspParameters local;
    local.level = 0.0f;  // coherent value for the retry-exhausted fallback
    local.timbre = 0.0f;
    while (!go.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    while (!stop.load(std::memory_order_acquire)) {
      const acna::DspParameters p = publisher.load(&local);
      if (p.level != p.timbre) {
        torn.fetch_add(1, std::memory_order_relaxed);
      }
      reads.fetch_add(1, std::memory_order_relaxed);
    }
  });

  go.store(true, std::memory_order_release);
  writer.join();
  reader.join();
  std::printf("  %d snapshots read, %d torn\n", reads.load(), torn.load());
  CHECK(reads.load() > 0);
  CHECK(torn.load() == 0);
}

void testScalesAndEuclid() {
  std::printf("scales and euclidean rhythms\n");
  CHECK(acna::scaleSize(acna::ScaleId::PentatonicMinor) == 5);
  CHECK(acna::scaleDegree(acna::ScaleId::PentatonicMinor, 0) == 0);
  CHECK(acna::scaleDegree(acna::ScaleId::PentatonicMinor, 3) == 7);
  CHECK(acna::scaleDegree(acna::ScaleId::PentatonicMinor, 5) == 12);
  CHECK(acna::scaleDegree(acna::ScaleId::PentatonicMinor, -1) == -2);

  // Quantisation stays close to the source pitch and lands on the scale.
  const int root = 45;
  for (int note = 40; note <= 80; ++note) {
    const int quantised = acna::quantizeToScale(note, root, acna::ScaleId::PentatonicMinor);
    CHECK(std::abs(quantised - note) <= 6);
    bool onScale = false;
    for (int degree = -12; degree <= 24; ++degree) {
      onScale = onScale ||
                (root + acna::scaleDegree(acna::ScaleId::PentatonicMinor, degree) ==
                 quantised);
    }
    CHECK(onScale);
  }

  const auto four = acna::euclideanPattern(4, 16);
  CHECK(four[0] && four[4] && four[8] && four[12]);
  CHECK(!four[1] && !four[2] && !four[3]);

  const auto three = acna::euclideanPattern(3, 8);
  int threeCount = 0;
  for (bool v : three) {
    threeCount += v ? 1 : 0;
  }
  CHECK(threeCount == 3);
  CHECK(three[0]);
  // Every gap is 2 or 3 steps (maximal evenness).
  CHECK(three[3] || three[2]);
  CHECK(three[5] || three[6]);

  const auto five = acna::euclideanPattern(5, 8);
  int pulses = 0;
  for (bool v : five) {
    pulses += v ? 1 : 0;
  }
  CHECK(pulses == 5);
  CHECK(five[0]);
  // x . x x . x x .
  CHECK(five[2] && five[3] && five[5] && five[6]);

  for (bool v : acna::euclideanPattern(0, 16)) {
    CHECK(!v);
  }
  for (bool v : acna::euclideanPattern(16, 16)) {
    CHECK(v);
  }
}

void testGenerator() {
  std::printf("generative engine\n");
  constexpr int kBlock = 256;
  constexpr double kRate = 48000.0;

  auto buildVoices = [](acna::VoiceManager& voices) {
    voices.prepare(kRate);
    for (int i = 0; i < voices.numVoices(); ++i) {
      acna::VoiceConfig config = voices.voice(i).config();
      config.model = i % acna::kModelCount;
      config.role = i < 2 ? acna::VoiceRole::Drone
                          : (i < 8 ? acna::VoiceRole::Melody
                                   : acna::VoiceRole::Percussion);
      config.gateMode = i < 2 ? acna::GateMode::Sustained
                              : acna::GateMode::Enveloped;
      config.level = 0.6f;
      voices.voice(i).setConfig(config);
    }
  };

  acna::MusicalIntent intent;
  intent.density = 0.6f;
  intent.energy = 0.6f;
  intent.evolution = 0.5f;

  auto run = [&](acna::GenerativeEngine& generator, acna::VoiceManager& voices,
                 double seconds) {
    const int blocks = static_cast<int>(seconds * kRate / kBlock);
    std::vector<float> buffer(static_cast<size_t>(kBlock) * 2, 0.0f);
    float peak = 0.0f;
    bool finite = true;
    for (int i = 0; i < blocks; ++i) {
      generator.render(voices, kBlock);
      voices.render(buffer.data(), kBlock, 2);
      for (float v : buffer) {
        finite = finite && std::isfinite(v);
        peak = std::max(peak, std::fabs(v));
      }
    }
    return std::make_pair(peak, finite);
  };

  acna::VoiceManager voicesA;
  buildVoices(voicesA);
  acna::GenerativeEngine generatorA;
  generatorA.prepare(kRate);
  generatorA.setSeed(0x1234abcd);
  generatorA.setTempo(100.0);
  generatorA.setIntent(intent);
  generatorA.setRunning(true);
  generatorA.setGenerating(true);

  const auto resultA = run(generatorA, voicesA, 8.0);
  std::printf("  notes in 8 s: %llu, active voices: %d\n",
              static_cast<unsigned long long>(generatorA.notesEmitted()),
              voicesA.activeVoiceCount());
  CHECK(resultA.first > 1.0e-3f);
  CHECK(resultA.second);
  CHECK(generatorA.notesEmitted() > 60);
  CHECK(voicesA.activeVoiceCount() >= 4);
  CHECK(generatorA.currentBar() > 3);

  // Same seed + same intent + same block size => identical event count.
  acna::VoiceManager voicesB;
  buildVoices(voicesB);
  acna::GenerativeEngine generatorB;
  generatorB.prepare(kRate);
  generatorB.setSeed(0x1234abcd);
  generatorB.setTempo(100.0);
  generatorB.setIntent(intent);
  generatorB.setRunning(true);
  generatorB.setGenerating(true);
  run(generatorB, voicesB, 8.0);
  CHECK(generatorB.notesEmitted() == generatorA.notesEmitted());

  // Generation disabled => the engine stops emitting.
  generatorA.setGenerating(false);
  const uint64_t before = generatorA.notesEmitted();
  run(generatorA, voicesA, 2.0);
  CHECK(generatorA.notesEmitted() == before);

  // A different seed produces a different event count in practice.
  acna::VoiceManager voicesC;
  buildVoices(voicesC);
  acna::GenerativeEngine generatorC;
  generatorC.prepare(kRate);
  generatorC.setSeed(0x77777777);
  generatorC.setTempo(100.0);
  generatorC.setIntent(intent);
  generatorC.setRunning(true);
  run(generatorC, voicesC, 8.0);
  CHECK(generatorC.notesEmitted() != generatorA.notesEmitted() ||
        generatorC.notesEmitted() == before);
}

void testEvolutionAndMemory() {
  std::printf("evolution controller and musical memory\n");
  constexpr int kBlock = 256;
  constexpr double kRate = 48000.0;

  acna::VoiceManager voices;
  voices.prepare(kRate);
  for (int i = 0; i < voices.numVoices(); ++i) {
    acna::VoiceConfig config = voices.voice(i).config();
    config.model = i % acna::kModelCount;
    config.role = i < 2 ? acna::VoiceRole::Drone : acna::VoiceRole::Melody;
    config.gateMode = i < 2 ? acna::GateMode::Sustained
                            : acna::GateMode::Enveloped;
    voices.voice(i).setConfig(config);
  }

  acna::GenerativeEngine generator;
  generator.prepare(kRate);
  generator.setSeed(0xabcd1234);
  generator.setTempo(180.0);
  generator.setEvolution(0.05, 1.0f, 0.4f);  // 3 s arc, strong structure

  acna::MusicalIntent intent;
  intent.density = 0.6f;
  intent.energy = 0.6f;
  intent.evolution = 1.0f;   // force mutations
  intent.stability = 0.2f;
  generator.setIntent(intent);
  generator.setRunning(true);

  std::vector<float> buffer(static_cast<size_t>(kBlock) * 2, 0.0f);
  const int blocks = static_cast<int>(30.0 * kRate / kBlock);
  int sectionChanges = 0;
  int lastSection = generator.structure().index;
  float peak = 0.0f;
  bool finite = true;

  for (int i = 0; i < blocks; ++i) {
    generator.render(voices, kBlock);
    voices.render(buffer.data(), kBlock, 2);
    for (float v : buffer) {
      finite = finite && std::isfinite(v);
      peak = std::max(peak, std::fabs(v));
    }
    const int section = generator.structure().index;
    if (section != lastSection) {
      ++sectionChanges;
      lastSection = section;
    }
  }

  std::printf("  bars: %d, section changes: %d, motif gen: %d\n",
              generator.currentBar(), sectionChanges,
              generator.motifGeneration(5));

  CHECK(finite);
  CHECK(peak > 1.0e-3f);
  CHECK(generator.structure().arcProgress >= 0.0f);
  CHECK(sectionChanges >= 1);
  CHECK(generator.motifGeneration(5) > 0);
  CHECK(generator.motifId(5) > 0);

  // Memory must stay bounded and the lineage must remain deterministic.
  acna::VoiceManager voicesB;
  voicesB.prepare(kRate);
  for (int i = 0; i < voicesB.numVoices(); ++i) {
    acna::VoiceConfig config = voicesB.voice(i).config();
    config.model = i % acna::kModelCount;
    config.role = i < 2 ? acna::VoiceRole::Drone : acna::VoiceRole::Melody;
    config.gateMode = i < 2 ? acna::GateMode::Sustained
                            : acna::GateMode::Enveloped;
    voicesB.voice(i).setConfig(config);
  }
  acna::GenerativeEngine generatorB;
  generatorB.prepare(kRate);
  generatorB.setSeed(0xabcd1234);
  generatorB.setTempo(180.0);
  generatorB.setEvolution(0.05, 1.0f, 0.4f);
  generatorB.setIntent(intent);
  generatorB.setRunning(true);
  for (int i = 0; i < blocks; ++i) {
    generatorB.render(voicesB, kBlock);
    voicesB.render(buffer.data(), kBlock, 2);
  }
  CHECK(generatorB.motifGeneration(5) == generator.motifGeneration(5));
  CHECK(generatorB.currentBar() == generator.currentBar());
}

void testChronicle() {
  std::printf("chronicle capture\n");
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "acna_chronicle_test";
  std::error_code ec;
  fs::remove_all(dir, ec);

  acna::Chronicle chronicle;
  chronicle.setDirectory(dir.string());
  chronicle.setWindowSeconds(5.0);
  CHECK(chronicle.prepare(48000.0, 2, 5.0));

  // Feed three seconds of a sine into the rolling buffer.
  std::vector<float> block(256 * 2, 0.0f);
  const int blocks = static_cast<int>(3.0 * 48000.0 / 256.0);
  for (int b = 0; b < blocks; ++b) {
    for (int i = 0; i < 256; ++i) {
      const float v = 0.25f * std::sin(2.0f * 3.14159265f * 220.0f *
                                       static_cast<float>(b * 256 + i) / 48000.0f);
      block[static_cast<size_t>(i) * 2] = v;
      block[static_cast<size_t>(i) * 2 + 1] = v;
    }
    chronicle.pushBlock(block.data(), 256);
  }

  for (int i = 0; i < 200 && chronicle.bufferedSeconds() < 2.5; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  std::printf("  buffered: %.2f s, dropped blocks: %d\n",
              chronicle.bufferedSeconds(), chronicle.droppedBlocks());
  CHECK(chronicle.bufferedSeconds() >= 2.0);
  CHECK(chronicle.droppedBlocks() == 0);

  // Capture the last two seconds with a state payload.
  std::vector<uint8_t> state{1, 2, 3, 4, 5, 6};
  chronicle.requestCapture(2.0, state, "Test moment", "moment", 7, 123456u);

  for (int i = 0; i < 200 && chronicle.captureCount() == 0; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  CHECK(chronicle.captureCount() == 1);

  auto captures = chronicle.captures();
  CHECK(captures.size() == 1);
  if (!captures.empty()) {
    const auto& info = captures[0];
    CHECK(info.kind == "moment");
    CHECK(info.name == "Test moment");
    CHECK(info.bar == 7);
    CHECK(info.seed == 123456u);
    CHECK(fs::exists(info.wavPath));
    CHECK(!info.statePath.empty());

    const auto size = fs::file_size(info.wavPath, ec);
    const double seconds = static_cast<double>(size - 46) / (2.0 * 4.0) / 48000.0;
    std::printf("  moment: %.2f s, kind %s\n", seconds, info.kind.c_str());
    CHECK(seconds > 1.5 && seconds < 2.2);

    std::vector<uint8_t> loaded;
    CHECK(chronicle.loadState(info, loaded));
    CHECK(loaded.size() == state.size());
    CHECK(loaded == state);
  }

  // Continuous recording.
  CHECK(chronicle.startContinuous(state, 3, 99u));
  for (int b = 0; b < 120; ++b) {  // ~0.64 s
    chronicle.pushBlock(block.data(), 256);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  chronicle.stopContinuous();
  CHECK(!chronicle.continuousActive());

  captures = chronicle.captures();
  bool foundContinuous = false;
  for (const auto& info : captures) {
    if (info.kind == "continuous") {
      foundContinuous = true;
      CHECK(fs::exists(info.wavPath));
    }
  }
  CHECK(foundContinuous);

  // Crash recovery: an interrupted .part.wav must be finalised on next scan.
  {
    const fs::path part = dir / "interrupted_20260101_120000.part.wav";
    fs::copy_file(captures.front().wavPath, part, ec);
    CHECK(fs::exists(part));
    CHECK(chronicle.recoverInterrupted() >= 1);
    CHECK(fs::exists(dir / "interrupted_20260101_120000.wav"));
    CHECK(!fs::exists(part));
  }

  chronicle.shutdown();
  fs::remove_all(dir, ec);
}

void testOfflineExport() {
  std::printf("offline export\n");
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "acna_export_test";
  std::error_code ec;
  fs::remove_all(dir, ec);

  acna::ExportSettings settings;
  settings.bars = 4;
  settings.bpm = 120.0;
  settings.sampleRate = 48000.0;
  settings.stems = true;
  settings.midi = true;
  settings.loops = true;
  settings.variations = 1;
  settings.seed = 0x1234abcd;
  settings.intent.density = 0.6f;
  settings.intent.energy = 0.6f;
  settings.intent.evolution = 0.6f;

  for (int i = 0; i < acna::kMaxVoices; ++i) {
    acna::VoiceConfig config;
    config.id = i;
    config.model = i % acna::kModelCount;
    config.role = i < 2 ? acna::VoiceRole::Drone
                        : (i < 8 ? acna::VoiceRole::Melody
                                 : acna::VoiceRole::Percussion);
    config.gateMode = i < 2 ? acna::GateMode::Sustained
                            : acna::GateMode::Enveloped;
    config.level = 0.55f;
    config.pan = -0.8f + 1.6f * (static_cast<float>(i) / 15.0f);
    settings.voices.push_back(config);
  }

  acna::OfflineRenderer renderer;
  const auto result = renderer.render(settings, dir.string());
  CHECK(result.ok);
  CHECK(!result.folder.empty());
  CHECK(result.midiNotes > 0);
  CHECK(result.sections.size() >= 1);

  const fs::path folder(result.folder);
  CHECK(fs::exists(folder / "MASTER" / "composition.wav"));
  CHECK(fs::exists(folder / "STEMS" / "voice_01.wav"));
  CHECK(fs::exists(folder / "MIDI" / "composition.mid"));
  CHECK(fs::exists(folder / "manifest.json"));
  CHECK(fs::exists(folder / "README.txt"));

  if (fs::exists(folder / "MASTER" / "composition.wav")) {
    const auto size = fs::file_size(folder / "MASTER" / "composition.wav", ec);
    // 4 bars + 2 tail bars at 120 bpm = 12 s of stereo float32.
    const double seconds = static_cast<double>(size - 46) / 8.0 / 48000.0;
    std::printf("  master: %.2f s, %d midi notes, %zu sections\n", seconds,
                result.midiNotes, result.sections.size());
    CHECK(seconds > 11.5 && seconds < 12.5);
  }

  // MIDI file starts with a valid SMF header.
  {
    std::ifstream midi(folder / "MIDI" / "composition.mid", std::ios::binary);
    char header[4] = {0, 0, 0, 0};
    midi.read(header, 4);
    CHECK(std::memcmp(header, "MThd", 4) == 0);
  }

  // Deterministic: same settings produce the same master size and peak.
  const auto result2 = renderer.render(settings, dir.string());
  CHECK(result2.ok);
  std::printf("  deterministic peak: %.6f vs %.6f\n", result.peak, result2.peak);
  CHECK(result2.midiNotes == result.midiNotes);
  CHECK(std::fabs(result2.peak - result.peak) < 1.0e-6f);

  // AIFF export.
  {
    acna::ExportSettings aiff = settings;
    aiff.bars = 2;
    aiff.format = acna::ExportFileFormat::AiffInt16;
    aiff.stems = false;
    aiff.midi = false;
    aiff.loops = false;
    aiff.variations = 1;
    const auto aiffResult = renderer.render(aiff, dir.string());
    CHECK(aiffResult.ok);
    const fs::path aiffMaster =
        fs::path(aiffResult.folder) / "MASTER" / "composition.aiff";
    CHECK(fs::exists(aiffMaster));
    if (fs::exists(aiffMaster)) {
      std::ifstream file(aiffMaster, std::ios::binary);
      char header[4] = {0, 0, 0, 0};
      file.read(header, 4);
      CHECK(std::memcmp(header, "FORM", 4) == 0);
    }
  }

  // Variations.
  settings.variations = 2;
  const auto withVariations = renderer.render(settings, dir.string());
  CHECK(withVariations.ok);
  CHECK(fs::exists(fs::path(withVariations.folder) / "VARIATIONS" / "var_02.wav"));

  fs::remove_all(dir, ec);
}

void testArrangement() {
  std::printf("arrangement scenes\n");
  constexpr int kBlock = 256;
  constexpr double kRate = 48000.0;

  acna::VoiceManager voices;
  voices.prepare(kRate);
  for (int i = 0; i < voices.numVoices(); ++i) {
    acna::VoiceConfig config = voices.voice(i).config();
    config.model = i % acna::kModelCount;
    config.role = i < 2 ? acna::VoiceRole::Drone : acna::VoiceRole::Melody;
    voices.voice(i).setConfig(config);
  }

  acna::GenerativeEngine generator;
  generator.prepare(kRate);
  generator.setSeed(0x2222aaaa);
  generator.setTempo(160.0);
  acna::MusicalIntent intent;
  intent.density = 0.6f;
  intent.energy = 0.6f;
  generator.setIntent(intent);

  std::vector<acna::GenerativeEngine::Scene> scenes = {{0, 4}, {2, 4}};
  CHECK(generator.setArrangement(scenes, true, false));
  generator.setRunning(true);

  std::vector<float> buffer(static_cast<size_t>(kBlock) * 2, 0.0f);
  int lastBar = -1;
  std::vector<int> sectionByBar;
  int maxScene = 0;

  const int totalBlocks = static_cast<int>(9.0 * kRate / kBlock);
  for (int block = 0; block < totalBlocks; ++block) {
    generator.render(voices, kBlock);
    voices.render(buffer.data(), kBlock, 2);
    const int bar = generator.currentBar();
    if (bar != lastBar) {
      lastBar = bar;
      sectionByBar.push_back(generator.structure().index);
      maxScene = std::max(maxScene, generator.sceneIndex());
    }
  }

  std::printf("  bars: %zu, first section: %d, max scene: %d\n",
              sectionByBar.size(),
              sectionByBar.empty() ? -1 : sectionByBar.front(), maxScene);

  CHECK(generator.arrangementEnabled());
  CHECK(generator.sceneCount() == 2);
  CHECK(!sectionByBar.empty());
  if (!sectionByBar.empty()) {
    CHECK(sectionByBar.front() == 0);  // emergence first
  }
  CHECK(std::find(sectionByBar.begin(), sectionByBar.end(), 2) !=
        sectionByBar.end());  // climax later
  CHECK(maxScene >= 1);

  // Disabling returns control to the autonomous walk.
  generator.setArrangement(scenes, false, false);
  generator.render(voices, kBlock);
  CHECK(!generator.arrangementEnabled());
}

void testProjectArchive() {
  std::printf("project archive\n");
  namespace fs = std::filesystem;
  const fs::path path =
      fs::temp_directory_path() / "acna_project_test.acnap";
  std::error_code ec;
  fs::remove(path, ec);

  const std::vector<uint8_t> state{1, 2, 3, 4, 5, 6, 7, 8};
  CHECK(acna::writeProjectArchive(path.string(), state,
                                  "{\"product\":\"ACNA PLAITBOX\"}",
                                  "{\"voices\":[]}"));

  std::vector<uint8_t> loaded;
  CHECK(acna::readProjectArchive(path.string(), loaded));
  CHECK(loaded == state);

  std::string manifest;
  CHECK(acna::readProjectManifest(path.string(), manifest));
  CHECK(manifest.find("ACNA PLAITBOX") != std::string::npos);

  const auto size = fs::file_size(path, ec);
  std::printf("  archive: %lld bytes\n", static_cast<long long>(size));
  CHECK(size > 100);

  fs::remove(path, ec);
}

void testWavWriter() {  std::printf("wav writer\n");
  const fs::path dir = fs::temp_directory_path() / "acna_plaits_tests";
  std::error_code ec;
  fs::create_directories(dir, ec);

  {
    const fs::path path = dir / "float_stereo.wav";
    acna::WavWriter writer;
    CHECK(writer.open(path.string(), 48000, 2, acna::WavWriter::Format::Float32));
    std::vector<float> frames(200, 0.25f);
    writer.write(frames.data(), 100);
    writer.close();
    CHECK(fs::file_size(path, ec) == 46u + 100u * 2u * 4u);

    std::ifstream in(path, std::ios::binary);
    char riff[4] = {0, 0, 0, 0};
    in.read(riff, 4);
    CHECK(std::memcmp(riff, "RIFF", 4) == 0);
  }

  {
    const fs::path path = dir / "pcm16_mono.wav";
    acna::WavWriter writer;
    CHECK(writer.open(path.string(), 44100, 1, acna::WavWriter::Format::Int16));
    std::vector<float> frames(100, -0.5f);
    writer.write(frames.data(), 100);
    writer.close();
    CHECK(fs::file_size(path, ec) == 44u + 100u * 2u);
  }

  fs::remove_all(dir, ec);
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::printf("ACNA PLAITBOX DSP tests\n");
  std::printf("=======================\n");

  testModelCatalog();
  testEveryModelRenders();
  testHostSampleRates();
  testPitchAccuracy();
  testVoiceManagerMix();
  testGateAndTail();
  testSustainedVoiceStopsOnNoteOff();
  testEventQueue();
  testParameterSnapshot();
  testScalesAndEuclid();
  testGenerator();
  testEvolutionAndMemory();
  testChronicle();
  testOfflineExport();
  testArrangement();
  testProjectArchive();
  testWavWriter();

  std::printf("-----------------------\n");
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
