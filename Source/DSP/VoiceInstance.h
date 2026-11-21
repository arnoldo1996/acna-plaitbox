#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "Core/ParameterPublisher.h"
#include "Core/SpscQueue.h"
#include "Core/Types.h"
#include "DSP/PlaitsAdapter.h"

namespace acna {

// Note events travel from the sequencer / MIDI / UI to the audio thread through
// this queue. Sample-accurate scheduling belongs to the event scheduler (M2);
// for now events are applied at the start of the next audio block.
struct VoiceEvent {
  enum class Type : uint8_t {
    NoteOn,
    NoteOff,
    AllNotesOff,
  };

  Type type = Type::NoteOff;
  float note = 60.0f;
  float velocity = 1.0f;
  float duration = 0.0f;  // 0 = held until NoteOff
  int sampleOffset = 0;   // position inside the next rendered block
};

// One independent music-making voice: a Plaits synthesis instance plus its
// musical identity, gate timing, level/pan stage and routing.
//
// Threading:
//   * Control thread (UI / generation / tests): setConfig(), noteOn(),
//     noteOff(). These only publish data through lock-free primitives.
//   * Audio thread: render(). It drains events and applies the latest parameter
//     snapshot at block boundaries. No allocation, no locks, no I/O.
class VoiceInstance {
 public:
  VoiceInstance();

  // Called while audio is stopped. Allocates buffers.
  void prepare(double sampleRate);
  void reset();

  VoiceConfig& config() { return config_; }
  const VoiceConfig& config() const { return config_; }
  void setConfig(const VoiceConfig& config);

  // Publishes the current configuration to the audio thread.
  void applyConfig();

  // Queues a note. Returns false if the event queue is full (the audio thread
  // is not keeping up, or events are being produced faster than audio runs).
  // `sampleOffset` positions the event inside the next rendered block, which is
  // how the scheduler gets sample-accurate timing.
  bool noteOn(float midiNote,
              float velocity,
              float durationSeconds = 0.0f,
              int sampleOffset = 0);
  bool noteOff(int sampleOffset = 0);
  bool allNotesOff(int sampleOffset = 0);

  // Renders this voice into an interleaved buffer (adds to it).
  void render(float* interleaved,
              int numFrames,
              int numChannels,
              float gainLeft,
              float gainRight);

  bool active() const { return active_.load(std::memory_order_acquire); }
  bool gateOpen() const { return gateOpen_.load(std::memory_order_acquire); }
  float peak() const { return peak_.load(std::memory_order_relaxed); }
  float currentPan() const { return audioParams_.pan; }
  const DspParameters& audioParameters() const { return audioParams_; }
  VoiceStatus status() const;

  uint32_t droppedEvents() const {
    return droppedEvents_.load(std::memory_order_relaxed);
  }

  PlaitsAdapter& dsp() { return dsp_; }
  const PlaitsAdapter& dsp() const { return dsp_; }

  static constexpr size_t kEventCapacity = 64;

 private:
  void handleEvent(const VoiceEvent& event);
  void syncParameters();
  void applyToDsp(const DspParameters& parameters);
  void renderChunk(float* interleaved,
                   int startSample,
                   int numFrames,
                   int numChannels,
                   float gainLeft,
                   float gainRight);

  PlaitsAdapter dsp_;
  VoiceConfig config_;

  SpscQueue<VoiceEvent, kEventCapacity> events_;
  ParameterPublisher publisher_;
  DspParameters audioParams_{};   // audio-thread view, read by the mixer too
  DspParameters lastApplied_{};   // what the DSP currently holds
  bool paramsValid_ = false;

  double sampleRate_ = 48000.0;
  std::vector<float> outBuffer_;
  std::vector<float> auxBuffer_;

  std::atomic<bool> active_{false};
  std::atomic<bool> gateOpen_{false};
  std::atomic<float> peak_{0.0f};
  std::atomic<uint32_t> droppedEvents_{0};

  // Audio-thread only.
  int gateRemaining_ = 0;  // samples, -1 = held until note off
  int idleSamples_ = 0;
  float velocityGain_ = 1.0f;
  float levelSmoothed_ = 0.0f;
  float blockPeak_ = 0.0f;
  int64_t samplesSinceStart_ = 0;
};

}  // namespace acna
