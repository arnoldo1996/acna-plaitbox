#pragma once

#include <memory>
#include <vector>

#include "Core/Types.h"
#include "DSP/VoiceInstance.h"

namespace acna {

// Owns the 16 synthesis instances and the master mix.
//
// The manager is deliberately ignorant of how notes are produced: the
// generative engine, the groovebox sequencer and external MIDI all talk to the
// same noteOn/noteOff surface. This is the seam that keeps the musical
// intelligence independent of Plaits.
class VoiceManager {
 public:
  VoiceManager();

  void prepare(double sampleRate);
  void reset();

  int numVoices() const { return static_cast<int>(voices_.size()); }

  VoiceInstance& voice(int index);
  const VoiceInstance& voice(int index) const;

  void setMute(int index, bool muted);
  void setSolo(int index, bool soloed);
  bool isAudible(int index) const;

  // Renders the full mix into `interleaved` (overwrites it).
  void render(float* interleaved, int numFrames, int numChannels);

  int activeVoiceCount() const;
  float peak() const { return peak_; }

 private:
  std::vector<std::unique_ptr<VoiceInstance>> voices_;
  std::vector<bool> muted_;
  std::vector<bool> soloed_;
  double sampleRate_ = 48000.0;
  float peak_ = 0.0f;
};

}  // namespace acna
