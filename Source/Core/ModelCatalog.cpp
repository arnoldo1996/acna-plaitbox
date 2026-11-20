#include "Core/Types.h"

namespace acna {
namespace {

// Product model order (bank A then bank B) mapped onto the upstream engine
// register. Slots 0..7 of the upstream register are engines added in a later
// Plaits firmware revision and are not part of the 1.0 model set.
constexpr ModelInfo kModels[kModelCount] = {
    {"Virtual Analogue", "A", "Bass, leads, drones", 8},
    {"Waveshaping", "A", "Harmonic textures", 9},
    {"FM", "A", "Metallic sounds, bells", 10},
    {"Grain / Formant", "A", "Ambient and granular textures", 11},
    {"Additive", "A", "Harmonic pads", 12},
    {"Wavetable", "A", "Digital textures", 13},
    {"Chord", "A", "Harmonic structures", 14},
    {"Speech", "A", "Vocal textures", 15},
    {"Granular", "B", "Texture and noise", 16},
    {"Filtered Noise", "B", "Atmospheres", 17},
    {"Particle", "B", "Percussive textures", 18},
    {"String", "B", "Plucks and resonances", 19},
    {"Modal", "B", "Bells and percussion", 20},
    {"Bass Drum", "B", "Kick generation", 21},
    {"Snare Drum", "B", "Snare generation", 22},
    {"Hi-hat", "B", "High-frequency percussion", 23},
};

}  // namespace

const ModelInfo& modelInfo(int model) {
  if (model < 0) {
    model = 0;
  } else if (model >= kModelCount) {
    model = kModelCount - 1;
  }
  return kModels[model];
}

const char* toString(VoiceRole role) {
  switch (role) {
    case VoiceRole::Drone: return "drone";
    case VoiceRole::Bass: return "bass";
    case VoiceRole::Lead: return "lead";
    case VoiceRole::Chord: return "chord";
    case VoiceRole::Melody: return "melody";
    case VoiceRole::Percussion: return "percussion";
    case VoiceRole::Texture: return "texture";
    case VoiceRole::Experimental: return "experimental";
  }
  return "melody";
}

const char* toString(TriggerMode mode) {
  switch (mode) {
    case TriggerMode::Sequenced: return "sequenced";
    case TriggerMode::Autonomous: return "autonomous";
    case TriggerMode::External: return "external";
  }
  return "autonomous";
}

}  // namespace acna
