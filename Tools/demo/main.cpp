// Renders a short ensemble demo of the current engine: 16 voices, a simple
// deterministic pattern generator and a pentatonic A-minor scale.
//
// This is not the product's generative engine (that is M2). It exists so that
// the M0 engine can be evaluated by ear with a single command.
//
// Usage: acna_demo [outputFile] [seconds]

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Core/Types.h"
#include "Core/WavWriter.h"
#include "DSP/VoiceManager.h"

namespace {

// Small deterministic LCG so that the demo is reproducible.
struct Rng {
  uint32_t state = 0x9e3779b9u;
  uint32_t next() {
    state = state * 1664525u + 1013904223u;
    return state;
  }
  float uniform() {
    return static_cast<float>(next() >> 8) / 16777216.0f;
  }
  int range(int lo, int hi) {
    return lo + static_cast<int>(uniform() * static_cast<float>(hi - lo + 1));
  }
};

struct Part {
  int step = 0;
  int length = 16;
  int channel = 0;
  int octave = 0;
  float probability = 0.7f;
  float duration = 0.2f;
};

constexpr int kScale[] = {0, 3, 5, 7, 10};  // A minor pentatonic
constexpr int kScaleSize = 5;

}  // namespace

int main(int argc, char** argv) {
  const std::string output = argc > 1 ? argv[1] : "renders/ensemble_demo.wav";
  const double seconds = argc > 2 ? std::max(4.0, std::atof(argv[2])) : 60.0;

  constexpr double kSampleRate = 48000.0;
  constexpr double kBpm = 90.0;
  constexpr int kBlock = 512;
  const int samplesPerStep = static_cast<int>(kSampleRate * 60.0 / kBpm / 4.0);

  acna::VoiceManager manager;
  manager.prepare(kSampleRate);

  Rng rng;

  // A deliberately varied ensemble: drones and textures hold, melodic voices
  // play short patterns, percussion fires on sparse subdivisions.
  struct RoleSetup {
    acna::VoiceRole role;
    int octave;
    float level;
    int length;
    float probability;
    float duration;
  };
  const RoleSetup roles[acna::kMaxVoices] = {
      {acna::VoiceRole::Drone, -24, 0.55f, 16, 0.25f, 3.0f},
      {acna::VoiceRole::Texture, -12, 0.35f, 12, 0.3f, 2.0f},
      {acna::VoiceRole::Bass, -24, 0.65f, 8, 0.6f, 0.35f},
      {acna::VoiceRole::Bass, -19, 0.5f, 11, 0.5f, 0.3f},
      {acna::VoiceRole::Chord, -12, 0.4f, 16, 0.4f, 1.2f},
      {acna::VoiceRole::Melody, 0, 0.5f, 7, 0.7f, 0.25f},
      {acna::VoiceRole::Melody, 12, 0.35f, 5, 0.55f, 0.2f},
      {acna::VoiceRole::Lead, 0, 0.4f, 13, 0.5f, 0.5f},
      {acna::VoiceRole::Texture, -12, 0.3f, 9, 0.35f, 1.5f},
      {acna::VoiceRole::Percussion, 0, 0.5f, 16, 0.5f, 0.15f},
      {acna::VoiceRole::Percussion, 0, 0.4f, 12, 0.35f, 0.12f},
      {acna::VoiceRole::Percussion, 0, 0.45f, 16, 0.6f, 0.1f},
      {acna::VoiceRole::Percussion, 0, 0.5f, 16, 0.5f, 0.1f},
      {acna::VoiceRole::Percussion, 0, 0.55f, 16, 0.55f, 0.1f},
      {acna::VoiceRole::Experimental, 0, 0.3f, 15, 0.3f, 0.8f},
      {acna::VoiceRole::Experimental, 12, 0.3f, 10, 0.35f, 0.6f},
  };

  std::vector<Part> parts(acna::kMaxVoices);

  for (int i = 0; i < acna::kMaxVoices; ++i) {
    const RoleSetup& setup = roles[i];
    acna::VoiceConfig config = manager.voice(i).config();
    config.model = i % acna::kModelCount;
    config.role = setup.role;
    config.pitch = 57.0f + static_cast<float>(setup.octave);
    config.harmonics = 0.25f + 0.5f * rng.uniform();
    config.timbre = 0.2f + 0.6f * rng.uniform();
    config.morph = 0.15f + 0.7f * rng.uniform();
    config.decay = 0.3f + 0.5f * rng.uniform();
    config.lpgColour = 0.3f + 0.5f * rng.uniform();
    config.level = setup.level;
    config.pan = -0.85f + 1.7f * (static_cast<float>(i) / 15.0f);
    config.auxSend = 0.1f + 0.35f * rng.uniform();
    config.gateMode = (setup.role == acna::VoiceRole::Drone ||
                       setup.role == acna::VoiceRole::Texture)
                          ? acna::GateMode::Sustained
                          : acna::GateMode::Enveloped;
    manager.voice(i).setConfig(config);

    parts[i].length = setup.length;
    parts[i].octave = setup.octave;
    parts[i].probability = setup.probability;
    parts[i].duration = setup.duration;
    parts[i].step = rng.range(0, setup.length - 1);
  }

  acna::WavWriter writer;
  if (!writer.open(output, static_cast<int>(kSampleRate), 2,
                   acna::WavWriter::Format::Float32)) {
    std::fprintf(stderr, "Cannot open %s\n", output.c_str());
    return 2;
  }

  std::vector<float> buffer(static_cast<size_t>(kBlock) * 2, 0.0f);
  const int totalFrames = static_cast<int>(seconds * kSampleRate);
  int rendered = 0;
  int samplesToNextStep = 0;
  float peak = 0.0f;

  while (rendered < totalFrames) {
    if (samplesToNextStep <= 0) {
      samplesToNextStep += samplesPerStep;
      for (int i = 0; i < acna::kMaxVoices; ++i) {
        Part& part = parts[static_cast<size_t>(i)];
        part.step = (part.step + 1) % part.length;
        if (rng.uniform() > part.probability) {
          continue;
        }
        const bool drone =
            manager.voice(i).config().gateMode == acna::GateMode::Sustained;
        const int degree = kScale[rng.range(0, kScaleSize - 1)];
        const int octaveShift = rng.range(-1, 1) * 12;
        const float note = 57.0f + static_cast<float>(part.octave + degree +
                                                     octaveShift);
        manager.voice(i).noteOn(note, 0.55f + 0.4f * rng.uniform(),
                                drone ? 0.0f : part.duration);
      }
    }

    const int frames = std::min(kBlock, totalFrames - rendered);
    manager.render(buffer.data(), frames, 2);
    // Master trim: several Plaits models legitimately exceed 0 dBFS on the
    // float bus; the demo is a listenable artifact, so keep it below full scale.
    for (auto& sample : buffer) {
      sample *= 0.8f;
    }
    writer.write(buffer.data(), frames);

    for (int i = 0; i < frames * 2; ++i) {
      peak = std::max(peak, std::fabs(buffer[static_cast<size_t>(i)]));
    }

    rendered += frames;
    samplesToNextStep -= frames;
  }

  writer.close();

  std::printf("ACNA PLAITBOX ensemble demo\n");
  std::printf("File        : %s\n", output.c_str());
  std::printf("Duration    : %.1f s at %.0f Hz\n", seconds, kSampleRate);
  std::printf("Voices      : %d (all models)\n", manager.numVoices());
  std::printf("Peak        : %.3f\n", peak);
  return 0;
}
