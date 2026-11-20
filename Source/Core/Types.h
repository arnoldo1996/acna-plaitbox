#pragma once

#include <cstdint>

namespace acna {

// Number of independent Plaits synthesis instances the engine is built around.
constexpr int kMaxVoices = 16;

// Number of synthesis models exposed to the product in version 1.
//
// The vendored Plaits firmware register contains 24 engine slots: the 16
// original models plus 8 engines added in a later firmware revision. The
// original 16 occupy slots 8..23 and are the models exposed here, in the same
// order as the product specification. `ModelCatalog.cpp` owns the single
// mapping between product model index and upstream engine slot.
constexpr int kModelCount = 16;

// The upstream DSP (plaits/dsp/dsp.h) is compiled for a 48 kHz engine clock,
// including every envelope time constant. Its pitch reference, however, is
// derived from the real I2S frame clock of the hardware,
// kCorrectedSampleRate = 47872.34 Hz. Playing the engine samples back at that
// rate reproduces hardware tuning; consuming them at 48000 would place every
// voice 4.6 cents sharp. The adapter therefore renders 48 kHz-style blocks and
// resamples from kEngineClockRate to the host rate.
constexpr int kEngineSampleRate = 48000;
constexpr double kEngineClockRate = 47872.34;

enum class VoiceRole {
  Drone,
  Bass,
  Lead,
  Chord,
  Melody,
  Percussion,
  Texture,
  Experimental,
};

const char* toString(VoiceRole role);

enum class TriggerMode {
  Sequenced,
  Autonomous,
  External,
};

const char* toString(TriggerMode mode);

// How the voice is gated.
//
//  Enveloped: the Plaits low-pass gate / internal decay envelope is driven by
//             note-on events. Correct for plucks, percussion and melodic lines.
//  Sustained: the gate is bypassed, producing a continuously running voice
//             with no envelope. Correct for drones and textures.
enum class GateMode {
  Enveloped,
  Sustained,
};

struct ModelInfo {
  const char* name;
  const char* bank;
  const char* primaryUse;
  // Index inside the upstream Plaits engine register (0..23).
  int engineSlot;
};

// Valid for model 0..kModelCount-1. Returns the last entry for out-of-range
// indices so that the DSP can never be pointed at an invalid engine slot.
const ModelInfo& modelInfo(int model);

struct VoiceConfig {
  int id = 0;
  bool enabled = true;

  int model = 0;                                  // 0..kModelCount-1
  VoiceRole role = VoiceRole::Melody;
  TriggerMode triggerMode = TriggerMode::Autonomous;
  GateMode gateMode = GateMode::Enveloped;

  float pitch = 60.0f;                            // MIDI note number
  float harmonics = 0.5f;                         // 0..1
  float timbre = 0.5f;                            // 0..1
  float morph = 0.5f;                             // 0..1
  float decay = 0.5f;                             // 0..1
  float lpgColour = 0.5f;                         // 0..1
  float level = 0.8f;                             // 0..1

  float pan = 0.0f;                               // -1 (left) .. +1 (right)
  float outSend = 1.0f;                           // 0..1, main output bus
  float auxSend = 0.0f;                           // 0..1, auxiliary output bus
  float effectsSend = 0.0f;                       // 0..1, shared FX bus (future)

  bool modulationEnabled = true;
  uint32_t randomSeed = 0;
};

struct VoiceStatus {
  bool active = false;      // gate open or tail still sounding
  bool muted = false;
  bool soloed = false;
  float peak = 0.0f;        // peak of the last rendered block
};

}  // namespace acna
