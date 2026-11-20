// Offline CPU benchmark: renders the full 16-voice engine and reports the
// realtime factor and how much of one CPU core the audio engine would use at
// the given sample rate.
//
// Usage: acna_bench [seconds]
//
// Note: this measures the DSP core only. Host buffering, UI, effects and
// capture are not part of the measurement.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "Core/Types.h"
#include "DSP/VoiceManager.h"

int main(int argc, char** argv) {
  double seconds = 30.0;
  if (argc > 1) {
    seconds = std::max(1.0, std::atof(argv[1]));
  }

  constexpr double kSampleRate = 48000.0;
  constexpr int kBlock = 256;

  acna::VoiceManager manager;
  manager.prepare(kSampleRate);

  // A deliberately dense worst case: all 16 voices active, every voice on a
  // different model, continuous retriggering.
  for (int i = 0; i < manager.numVoices(); ++i) {
    acna::VoiceConfig config = manager.voice(i).config();
    config.model = i % acna::kModelCount;
    config.pitch = 36.0f + static_cast<float>(i) * 2.0f;
    config.harmonics = 0.35f + 0.04f * static_cast<float>(i % 8);
    config.timbre = 0.4f + 0.05f * static_cast<float>(i % 6);
    config.morph = 0.3f + 0.06f * static_cast<float>(i % 5);
    config.level = 0.7f;
    config.pan = -0.9f + 1.8f * (static_cast<float>(i) / 15.0f);
    config.gateMode = acna::GateMode::Enveloped;
    manager.voice(i).setConfig(config);
    manager.voice(i).noteOn(config.pitch, 0.9f, 0.25f);
  }

  const int totalFrames = static_cast<int>(seconds * kSampleRate);
  std::vector<float> buffer(static_cast<size_t>(kBlock) * 2, 0.0f);

  float peak = 0.0f;
  int rendered = 0;
  int retriggerCountdown = 0;
  long long activeVoiceSamples = 0;
  int blocks = 0;

  const auto started = std::chrono::steady_clock::now();
  while (rendered < totalFrames) {
    const int frames = std::min(kBlock, totalFrames - rendered);

    if (retriggerCountdown <= 0) {
      retriggerCountdown += static_cast<int>(0.05 * kSampleRate);
      for (int i = 0; i < manager.numVoices(); ++i) {
        const acna::VoiceConfig& config = manager.voice(i).config();
        manager.voice(i).noteOn(config.pitch + static_cast<float>(i % 3) * 12.0f,
                                0.85f, 0.3f);
      }
    }
    retriggerCountdown -= frames;

    manager.render(buffer.data(), frames, 2);
    activeVoiceSamples += manager.activeVoiceCount();
    ++blocks;
    for (int i = 0; i < frames * 2; ++i) {
      peak = std::max(peak, std::fabs(buffer[static_cast<size_t>(i)]));
    }
    rendered += frames;
  }
  const auto finished = std::chrono::steady_clock::now();

  const double wall =
      std::chrono::duration<double>(finished - started).count();
  const double audioSeconds = static_cast<double>(rendered) / kSampleRate;
  const double realtimeFactor = audioSeconds / std::max(1.0e-9, wall);
  const double coreUsage = 100.0 * wall / audioSeconds;

  std::printf("ACNA PLAITBOX - 16-voice DSP benchmark\n");
  std::printf("Sample rate      : %.0f Hz\n", kSampleRate);
  std::printf("Voices           : %d (average active %.1f)\n", manager.numVoices(),
              blocks > 0 ? static_cast<double>(activeVoiceSamples) / blocks : 0.0);
  std::printf("Audio rendered   : %.2f s\n", audioSeconds);
  std::printf("Wall clock       : %.3f s\n", wall);
  std::printf("Realtime factor  : %.1fx\n", realtimeFactor);
  std::printf("One core usage   : %.1f %%\n", coreUsage);
  std::printf("Peak output      : %.4f\n", peak);
  return 0;
}
