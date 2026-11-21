// Renders the autonomous generation engine offline.
//
// This is the M2 listening/verification tool: the same GenerativeEngine that
// runs in the plugin drives the 16-voice engine into a WAV file, with no DAW
// and no realtime constraints.
//
// Usage: acna_generate [output.wav] [seconds] [bpm] [seed]

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Core/Types.h"
#include "Core/WavWriter.h"
#include "Generation/GenerativeEngine.h"
#include "DSP/VoiceManager.h"

int main(int argc, char** argv) {
  const std::string output = argc > 1 ? argv[1] : "renders/generative_demo.wav";
  const double seconds = argc > 2 ? std::max(4.0, std::atof(argv[2])) : 90.0;
  const double bpm = argc > 3 ? std::max(40.0, std::atof(argv[3])) : 96.0;
  const uint32_t seed = argc > 4 ? static_cast<uint32_t>(std::atoi(argv[4]))
                                 : 0x5eed1234u;

  constexpr double kSampleRate = 48000.0;
  constexpr int kBlock = 256;

  acna::VoiceManager voices;
  voices.prepare(kSampleRate);

  // Ensemble layout: drones and textures hold, bass/chords/melody carry the
  // material, percussion plays Euclidean patterns.
  struct RoleSetup {
    acna::VoiceRole role;
    float level;
    int octave;
  };
  const RoleSetup layout[acna::kMaxVoices] = {
      {acna::VoiceRole::Drone, 0.42f, -12},
      {acna::VoiceRole::Texture, 0.30f, 0},
      {acna::VoiceRole::Bass, 0.55f, -24},
      {acna::VoiceRole::Bass, 0.45f, -19},
      {acna::VoiceRole::Chord, 0.38f, -12},
      {acna::VoiceRole::Melody, 0.45f, 0},
      {acna::VoiceRole::Melody, 0.32f, 12},
      {acna::VoiceRole::Lead, 0.36f, 0},
      {acna::VoiceRole::Texture, 0.28f, 0},
      {acna::VoiceRole::Percussion, 0.42f, 0},
      {acna::VoiceRole::Percussion, 0.34f, 0},
      {acna::VoiceRole::Percussion, 0.36f, 0},
      {acna::VoiceRole::Percussion, 0.30f, 0},
      {acna::VoiceRole::Percussion, 0.34f, 0},
      {acna::VoiceRole::Experimental, 0.22f, 0},
      {acna::VoiceRole::Experimental, 0.20f, 12},
  };

  for (int i = 0; i < acna::kMaxVoices; ++i) {
    acna::VoiceConfig config;
    config.id = i;
    config.model = i % acna::kModelCount;
    config.role = layout[i].role;
    config.gateMode = (layout[i].role == acna::VoiceRole::Drone ||
                       layout[i].role == acna::VoiceRole::Texture)
                          ? acna::GateMode::Sustained
                          : acna::GateMode::Enveloped;
    config.level = layout[i].level;
    config.harmonics = 0.25f + 0.5f * (static_cast<float>(i % 5) / 4.0f);
    config.timbre = 0.3f + 0.55f * (static_cast<float>(i % 7) / 6.0f);
    config.morph = 0.2f + 0.6f * (static_cast<float>((i * 3) % 7) / 6.0f);
    config.decay = 0.35f + 0.5f * (static_cast<float>(i % 4) / 3.0f);
    config.lpgColour = 0.4f + 0.4f * (static_cast<float>(i % 3) / 2.0f);
    config.pan = -0.8f + 1.6f * (static_cast<float>(i) / 15.0f);
    config.auxSend = 0.15f;
    voices.voice(i).setConfig(config);
  }

  acna::GenerativeEngine generator;
  generator.prepare(kSampleRate);
  generator.setSeed(seed);
  generator.setTempo(bpm);

  acna::MusicalIntent intent;
  intent.rootNote = 45;
  intent.scale = acna::ScaleId::PentatonicMinor;
  intent.density = 0.55f;
  intent.energy = 0.6f;
  intent.complexity = 0.45f;
  intent.stability = 0.6f;
  intent.evolution = 0.4f;
  intent.harmonicDrift = 0.3f;
  generator.setIntent(intent);
  generator.setEvolution(15.0, 0.6f, 0.3f);
  generator.setRunning(true);
  generator.setGenerating(true);

  acna::WavWriter writer;
  if (!writer.open(output, static_cast<int>(kSampleRate), 2,
                   acna::WavWriter::Format::Float32)) {
    std::fprintf(stderr, "Cannot open %s\n", output.c_str());
    return 2;
  }

  std::vector<float> buffer(static_cast<size_t>(kBlock) * 2, 0.0f);
  const int totalFrames = static_cast<int>(seconds * kSampleRate);
  int rendered = 0;
  float peak = 0.0f;
  bool finite = true;

  while (rendered < totalFrames) {
    const int frames = std::min(kBlock, totalFrames - rendered);
    generator.render(voices, frames);
    voices.render(buffer.data(), frames, 2);

    for (int i = 0; i < frames * 2; ++i) {
      const float v = buffer[static_cast<size_t>(i)];
      finite = finite && std::isfinite(v);
      peak = std::max(peak, std::fabs(v));
    }

    // Same 0.8 master trim as the other demo renderers.
    for (auto& sample : buffer) {
      sample *= 0.8f;
    }
    writer.write(buffer.data(), frames);
    rendered += frames;
  }
  writer.close();

  std::printf("ACNA PLAITBOX generative render\n");
  std::printf("File          : %s\n", output.c_str());
  std::printf("Duration      : %.1f s at %.0f bpm\n", seconds, bpm);
  std::printf("Seed          : 0x%08x\n", seed);
  std::printf("Notes emitted : %llu\n",
              static_cast<unsigned long long>(generator.notesEmitted()));
  std::printf("Bars          : %d\n", generator.currentBar());
  std::printf("Section       : %s\n", generator.structure().name);
  std::printf("Peak          : %.3f\n", peak);
  std::printf("Result        : %s\n", finite ? "OK" : "FAIL (non-finite)");
  return finite ? 0 : 1;
}
