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
#include <vector>

#include "Core/Types.h"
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
    CHECK(stats.peak < 1.5f);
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
  constexpr double kSampleRate = 48000.0;

  acna::PlaitsAdapter adapter;
  adapter.prepare(kSampleRate);
  adapter.setModel(0);  // virtual analogue: a stable, harmonic-rich reference
  adapter.setGateMode(acna::GateMode::Sustained);
  adapter.setPitch(69.0f);  // A4
  adapter.setHarmonics(0.5f);
  adapter.setTimbre(0.5f);
  adapter.setMorph(0.5f);
  adapter.setGate(true);

  constexpr int kFrames = 48000;
  std::vector<float> out(kFrames, 0.0f);
  std::vector<float> aux(kFrames, 0.0f);
  adapter.render(out.data(), aux.data(), kFrames);

  // Analyse the second half to avoid the attack transient.
  std::vector<float> window(out.begin() + kFrames / 2, out.end());

  // Upstream derives pitch from kCorrectedSampleRate (47872.34 Hz). The adapter
  // plays the engine back at that rate so A4 lands on 440 Hz rather than 4.6
  // cents sharp.
  double bestFreq = 0.0;
  double bestEnergy = -1.0;
  for (double f = 400.0; f <= 480.0; f += 0.25) {
    const double e = goertzelEnergy(window, kSampleRate, f);
    if (e > bestEnergy) {
      bestEnergy = e;
      bestFreq = f;
    }
  }

  const double fundamental = goertzelEnergy(window, kSampleRate, bestFreq);
  const double half = goertzelEnergy(window, kSampleRate, bestFreq * 0.5);
  const double octave = goertzelEnergy(window, kSampleRate, bestFreq * 2.0);

  std::printf("  estimated fundamental: %.2f Hz (expected 440.0)\n", bestFreq);
  CHECK(std::fabs(bestFreq - 440.0) < 2.0);
  CHECK(fundamental > half);
  CHECK(fundamental > octave);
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
  CHECK(manager.voice(0).active());

  std::vector<float> buffer(256 * 2, 0.0f);
  for (int i = 0; i < 400; ++i) {  // ~2.1 s
    manager.render(buffer.data(), 256, 2);
  }
  CHECK(!manager.voice(0).active());
  CHECK(manager.activeVoiceCount() == 0);
}

void testWavWriter() {
  std::printf("wav writer\n");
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
  std::printf("ACNA PLAITBOX DSP tests\n");
  std::printf("=======================\n");

  testModelCatalog();
  testEveryModelRenders();
  testHostSampleRates();
  testPitchAccuracy();
  testVoiceManagerMix();
  testGateAndTail();
  testWavWriter();

  std::printf("-----------------------\n");
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
