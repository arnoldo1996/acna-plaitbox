#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "Core/SpscQueue.h"
#include "Core/Types.h"
#include "DSP/VoiceManager.h"
#include "Generation/Musical.h"

namespace acna {

// Autonomous musical generation (FR-03 levels 1-4).
//
// The engine owns the clock and the musical decisions; it never touches audio.
// Each step it decides which voices should speak and pushes timestamped note
// events into the voice queues, which then execute them with sample accuracy.
//
// Levels of the specification that live here:
//   * L1 musical intent  -> MusicalIntent (key, scale, density, energy, ...)
//   * L2 composition     -> bar/phrase structure, harmonic root movement
//   * L3 pattern         -> Euclidean masks, motifs, mutation
//   * L4 event           -> note events with sample offsets
// Musical memory (L5) starts with motifs and their variation lineage.
class GenerativeEngine {
 public:
  GenerativeEngine();

  void prepare(double sampleRate);
  void reset();

  // Control-thread API. Safe to call while audio runs. setIntent returns false
  // when the queue is momentarily full; the caller should retry next block.
  bool setIntent(const MusicalIntent& intent);
  void setGenerating(bool generating);
  bool generating() const { return generating_.load(std::memory_order_relaxed); }
  void setRunning(bool running);
  bool running() const { return running_.load(std::memory_order_relaxed); }
  void setSeed(uint32_t seed);
  uint32_t seed() const { return seed_.load(std::memory_order_relaxed); }
  void regenerate();

  // Audio-thread API.
  void setTempo(double bpm);
  void render(VoiceManager& voices, int numSamples);

  // ---- UI feedback ------------------------------------------------------
  float activity(int voice) const {
    return activity_[static_cast<size_t>(clampIndex(voice))].load(std::memory_order_relaxed);
  }
  float stepPhase() const { return stepPhase_.load(std::memory_order_relaxed); }
  int currentStep() const { return currentStep_.load(std::memory_order_relaxed); }
  int currentBar() const { return currentBar_.load(std::memory_order_relaxed); }
  double tempo() const { return tempo_.load(std::memory_order_relaxed); }
  uint64_t notesEmitted() const {
    return notesEmitted_.load(std::memory_order_relaxed);
  }

 private:
  struct VoiceState {
    Rng rng{0x9e3779b9u};
    int patternLength = 16;
    int motif[8] = {0, 2, 4, 2, 0, -2, 0, 4};
    int motifLength = 8;
    int motifPos = 0;
    int pulses = 8;
    int rotation = 0;
    int octave = 0;
    float gateSteps = 0.8f;
    float activity = 0.0f;
  };

  static int clampIndex(int index);

  void drainControls();
  void fireStep(VoiceManager& voices, int sampleOffset);
  void fireVoice(int voice, VoiceManager& voices, int sampleOffset);
  void onBar();
  void evolvePatterns();
  void updateActivity(int numSamples);

  int baseStepForRole(int role) const;
  int pulsesForRole(int role) const;
  int pitchForVoice(int voice, int role, const DspParameters& params, VoiceState& state);

  VoiceState states_[kMaxVoices];

  SpscQueue<MusicalIntent, 4> intentQueue_;
  MusicalIntent intent_{};

  std::atomic<bool> generating_{true};
  std::atomic<bool> running_{false};
  std::atomic<uint32_t> seed_{0x5eed1234u};
  std::atomic<uint32_t> requestedSeed_{0};
  std::atomic<bool> reseed_{false};
  std::atomic<double> tempo_{120.0};
  std::atomic<uint64_t> notesEmitted_{0};
  std::atomic<float> stepPhase_{0.0f};
  std::atomic<int> currentStep_{0};
  std::atomic<int> currentBar_{0};
  std::array<std::atomic<float>, kMaxVoices> activity_{};

  double sampleRate_ = 48000.0;
  double samplesPerStep_ = 6000.0;
  double samplesToNextStep_ = 0.0;
  int64_t globalStep_ = 0;
  int barCount_ = 0;
  int harmonicRoot_ = 0;
  uint32_t activeSeed_ = 0x5eed1234u;
  bool wasRunning_ = false;
};

}  // namespace acna
