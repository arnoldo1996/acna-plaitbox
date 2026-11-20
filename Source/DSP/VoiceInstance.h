#pragma once

#include <cstdint>
#include <vector>

#include "Core/Types.h"
#include "DSP/PlaitsAdapter.h"

namespace acna {

// One independent music-making voice: a Plaits synthesis instance plus its
// musical identity, gate timing, level/pan stage and routing.
class VoiceInstance {
 public:
  VoiceInstance();

  void prepare(double sampleRate);
  void reset();

  VoiceConfig& config() { return config_; }
  const VoiceConfig& config() const { return config_; }
  void setConfig(const VoiceConfig& config);

  // Re-reads the human-facing configuration into the DSP parameters.
  void applyConfig();

  // `durationSeconds <= 0` holds the gate until noteOff().
  void noteOn(float midiNote, float velocity, float durationSeconds = 0.0f);
  void noteOff();

  // Renders this voice into an interleaved stereo buffer (adds to it).
  // `gainLeft` / `gainRight` apply the mixer pan and mute/solo state.
  void render(float* interleaved,
              int numFrames,
              int numChannels,
              float gainLeft,
              float gainRight);

  bool active() const { return active_; }
  bool gateOpen() const { return gateOpen_; }
  float peak() const { return peak_; }
  VoiceStatus status() const;

  PlaitsAdapter& dsp() { return dsp_; }
  const PlaitsAdapter& dsp() const { return dsp_; }

 private:
  PlaitsAdapter dsp_;
  VoiceConfig config_;

  double sampleRate_ = 48000.0;
  std::vector<float> outBuffer_;
  std::vector<float> auxBuffer_;

  bool gateOpen_ = false;
  bool active_ = false;
  int gateRemaining_ = 0;   // samples, -1 = held until noteOff()
  int idleSamples_ = 0;
  float velocityGain_ = 1.0f;
  float levelSmoothed_ = 0.0f;
  float peak_ = 0.0f;
  int64_t samplesSinceStart_ = 0;
};

}  // namespace acna
