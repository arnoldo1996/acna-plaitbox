#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>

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

  // ---- M3: evolution and memory ----------------------------------------
  // Long-form controls. All are safe to change while audio runs.
  void setEvolution(double arcMinutes, float structure, float memoryAmount);
  double arcMinutes() const { return arcMinutes_.load(std::memory_order_relaxed); }
  float structureAmount() const { return structure_.load(std::memory_order_relaxed); }
  float memoryAmount() const { return memory_.load(std::memory_order_relaxed); }

  struct StructureInfo {
    const char* name = "DEVELOPMENT";
    int index = 1;
    int barsRemaining = 0;
    float arcProgress = 0.0f;
    float densityScale = 1.0f;
    float energyScale = 1.0f;
  };
  StructureInfo structure() const;

  // Motif lineage for the UI (per voice).
  int motifId(int voice) const;
  int motifGeneration(int voice) const;
  bool motifReprise(int voice) const;

  // Offline export taps every note the generator emits. The callback runs on
  // the rendering thread, so keep it cheap; it is not used during live audio.
  struct NoteRecord {
    int voice = 0;
    int note = 60;
    float velocity = 0.8f;
    double startBeats = 0.0;
    double durationBeats = 1.0;
  };
  void setNoteCallback(std::function<void(const NoteRecord&)> callback);

  // ---- M6: arrangement --------------------------------------------------
  // A fixed scene sequence that overrides the autonomous section walk.
  struct Scene {
    int section = 1;  // 0 emergence .. 4 return
    int bars = 8;
  };

  bool setArrangement(const std::vector<Scene>& scenes, bool enabled, bool loop);
  bool arrangementEnabled() const;
  int sceneIndex() const {
    return sceneIndexOut_.load(std::memory_order_relaxed);
  }
  int sceneBars() const { return sceneBarsOut_.load(std::memory_order_relaxed); }
  int sceneCount() const {
    return sceneCountOut_.load(std::memory_order_relaxed);
  }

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
  struct StoredMotif {
    uint32_t id = 0;
    int degrees[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    int length = 8;
    int generation = 0;
  };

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

    // Musical memory (M3): lineage of this voice's motif.
    uint32_t motifId = 0;
    uint32_t motifParent = 0;
    int motifGeneration = 0;
    bool reprise = false;
    StoredMotif memory[6];
    int memoryCount = 0;
    int memoryWrite = 0;
  };

  struct ArrangementSnapshot {
    static constexpr int kMaxScenes = 32;
    int count = 0;
    Scene scenes[kMaxScenes];
    bool enabled = false;
    bool loop = true;
  };

  static int clampIndex(int index);

  void drainControls();
  void fireStep(VoiceManager& voices, int sampleOffset);
  void fireVoice(int voice, VoiceManager& voices, int sampleOffset);
  void onBar();
  void evolvePatterns();
  void updateActivity(int numSamples);

  void updateEvolution();
  void nextSection();
  float effectiveDensity() const;
  float effectiveEnergy() const;
  void rememberMotif(VoiceState& state, bool repriseMode);
  void publishMotif(int voice);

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
  std::function<void(const NoteRecord&)> noteCallback_;

  // ---- arrangement ------------------------------------------------------
  SpscQueue<ArrangementSnapshot, 4> arrangementQueue_;
  ArrangementSnapshot arrangement_{};
  int sceneIndex_ = 0;
  int barsIntoScene_ = 0;
  std::atomic<int> sceneIndexOut_{0};
  std::atomic<int> sceneBarsOut_{0};
  std::atomic<int> sceneCountOut_{0};
  std::atomic<bool> arrangementEnabled_{false};
  void applyArrangementScene();

  // ---- evolution / structure -------------------------------------------
  std::atomic<double> arcMinutes_{60.0};
  std::atomic<float> structure_{0.5f};
  std::atomic<float> memory_{0.25f};
  std::atomic<int> sectionIndex_{1};
  std::atomic<int> sectionBarsLeftOut_{0};
  std::atomic<float> arcProgress_{0.0f};
  std::atomic<float> densityScale_{1.0f};
  std::atomic<float> energyScale_{1.0f};

  int section_ = 1;          // 0 emergence, 1 development, 2 climax, 3 drift, 4 return
  int sectionBarsLeft_ = 16;
  double arcBars_ = 0.0;
  uint32_t nextMotifId_ = 1;
  uint32_t memoryRng_ = 0x1f123bb5u;

  std::array<std::atomic<int>, kMaxVoices> motifIdOut_{};
  std::array<std::atomic<int>, kMaxVoices> motifGenOut_{};
  std::array<std::atomic<int>, kMaxVoices> motifRepriseOut_{};
};

}  // namespace acna
