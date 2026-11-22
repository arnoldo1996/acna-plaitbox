#include "Generation/GenerativeEngine.h"

#include <algorithm>
#include <cmath>

namespace acna {
namespace {

float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }

uint32_t mixSeed(uint32_t seed, uint32_t salt) {
  uint32_t x = seed ^ (salt * 0x9e3779b9u);
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x == 0 ? 0x6d2b79f5u : x;
}

}  // namespace

GenerativeEngine::GenerativeEngine() {
  for (auto& a : activity_) {
    a.store(0.0f, std::memory_order_relaxed);
  }
  intent_.rootNote = 45;
  intent_.scale = ScaleId::PentatonicMinor;
  for (auto& state : states_) {
    state.rng.seed(0x9e3779b9u);
  }
  reset();
}

int GenerativeEngine::clampIndex(int index) {
  return std::max(0, std::min(kMaxVoices - 1, index));
}

void GenerativeEngine::prepare(double sampleRate) {
  sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
  reset();
}

void GenerativeEngine::reset() {
  activeSeed_ = seed_.load(std::memory_order_relaxed);
  if (activeSeed_ == 0) {
    activeSeed_ = 0x5eed1234u;
  }

  for (int i = 0; i < kMaxVoices; ++i) {
    VoiceState& state = states_[i];
    state.rng.seed(mixSeed(activeSeed_, static_cast<uint32_t>(i + 1)));
    state.motifLength = 8;
    for (int m = 0; m < 8; ++m) {
      state.motif[m] = state.rng.range(-2, 4);
    }
    state.motifPos = 0;
    state.octave = (i % 3 == 2) ? 12 : 0;
    state.gateSteps = 0.8f;
    state.activity = 0.0f;
    state.rotation = state.rng.range(0, 15);

    state.pulses = 8;
    // Polymeter identities: voices keep independent pattern lengths, which is
    // what makes the ensemble drift instead of looping in lockstep.
    switch (i) {
      case 0: case 1: case 8: state.patternLength = 64; break;
      case 2: case 3: state.patternLength = 16; break;
      case 4: state.patternLength = 32; break;
      case 5: state.patternLength = 32; break;
      case 6: state.patternLength = 24; break;
      case 7: state.patternLength = 24; break;
      case 9: state.patternLength = 16; break;
      case 10: state.patternLength = 12; break;
      case 11: state.patternLength = 11; break;
      case 12: state.patternLength = 15; break;
      case 13: state.patternLength = 16; break;
      case 14: state.patternLength = 20; break;
      case 15: state.patternLength = 28; break;
      default: state.patternLength = 16; break;
    }

    // Musical memory: every voice starts with an original motif (generation 0).
    state.motifId = nextMotifId_++;
    state.motifParent = 0;
    state.motifGeneration = 0;
    state.reprise = false;
    state.memoryCount = 1;
    state.memoryWrite = 1;
    state.memory[0].id = state.motifId;
    state.memory[0].generation = 0;
    state.memory[0].length = state.motifLength;
    for (int m = 0; m < 8; ++m) {
      state.memory[0].degrees[m] = state.motif[m];
    }
    publishMotif(i);
  }

  section_ = 1;
  sectionBarsLeft_ = 16;
  arcBars_ = 1.0;
  densityScale_.store(1.0f, std::memory_order_relaxed);
  energyScale_.store(1.0f, std::memory_order_relaxed);
  arcProgress_.store(0.0f, std::memory_order_relaxed);
  sectionIndex_.store(section_, std::memory_order_relaxed);
  sectionBarsLeftOut_.store(sectionBarsLeft_, std::memory_order_relaxed);

  sceneIndex_ = 0;
  barsIntoScene_ = 0;
  sceneIndexOut_.store(0, std::memory_order_relaxed);
  sceneBarsOut_.store(0, std::memory_order_relaxed);
  sceneCountOut_.store(arrangement_.count, std::memory_order_relaxed);
  arrangementEnabled_.store(arrangement_.enabled, std::memory_order_relaxed);
  if (arrangement_.enabled && arrangement_.count > 0) {
    applyArrangementScene();
  }

  globalStep_ = 0;
  barCount_ = 0;
  harmonicRoot_ = 0;
  samplesToNextStep_ = 0.0;
  samplesPerStep_ = sampleRate_ * 60.0 / (std::max(30.0, tempo_.load(std::memory_order_relaxed)) *
                            static_cast<double>(intent_.stepsPerBeat));
  currentBar_.store(0, std::memory_order_relaxed);
  notesEmitted_.store(0, std::memory_order_relaxed);
  currentStep_.store(0, std::memory_order_relaxed);
  stepPhase_.store(0.0f, std::memory_order_relaxed);
  wasRunning_ = false;
}

bool GenerativeEngine::setIntent(const MusicalIntent& intent) {
  return intentQueue_.push(intent);
}

void GenerativeEngine::setEvolution(double arcMinutes, float structure,
                                    float memoryAmount) {
  arcMinutes_.store(std::max(1.0, std::min(1440.0, arcMinutes)),
                    std::memory_order_relaxed);
  structure_.store(std::max(0.0f, std::min(1.0f, structure)),
                   std::memory_order_relaxed);
  memory_.store(std::max(0.0f, std::min(1.0f, memoryAmount)),
                std::memory_order_relaxed);
}

GenerativeEngine::StructureInfo GenerativeEngine::structure() const {
  static const char* kNames[] = {"EMERGENCE", "DEVELOPMENT", "CLIMAX", "DRIFT",
                                 "RETURN"};
  StructureInfo info;
  const int index = std::max(0, std::min(4, sectionIndex_.load(std::memory_order_relaxed)));
  info.name = kNames[index];
  info.index = index;
  info.barsRemaining = sectionBarsLeftOut_.load(std::memory_order_relaxed);
  info.arcProgress = arcProgress_.load(std::memory_order_relaxed);
  info.densityScale = densityScale_.load(std::memory_order_relaxed);
  info.energyScale = energyScale_.load(std::memory_order_relaxed);
  return info;
}

int GenerativeEngine::motifId(int voice) const {
  return motifIdOut_[static_cast<size_t>(clampIndex(voice))].load(
      std::memory_order_relaxed);
}

int GenerativeEngine::motifGeneration(int voice) const {
  return motifGenOut_[static_cast<size_t>(clampIndex(voice))].load(
      std::memory_order_relaxed);
}

bool GenerativeEngine::motifReprise(int voice) const {
  return motifRepriseOut_[static_cast<size_t>(clampIndex(voice))].load(
             std::memory_order_relaxed) != 0;
}

void GenerativeEngine::setNoteCallback(
    std::function<void(const NoteRecord&)> callback) {
  noteCallback_ = std::move(callback);
}

bool GenerativeEngine::setArrangement(const std::vector<Scene>& scenes,
                                      bool enabled, bool loop) {
  ArrangementSnapshot snapshot;
  snapshot.count = static_cast<int>(std::min<size_t>(scenes.size(), 32));
  for (int i = 0; i < snapshot.count; ++i) {
    snapshot.scenes[i].section = std::max(0, std::min(4, scenes[static_cast<size_t>(i)].section));
    snapshot.scenes[i].bars = std::max(1, std::min(256, scenes[static_cast<size_t>(i)].bars));
  }
  snapshot.enabled = enabled && snapshot.count > 0;
  snapshot.loop = loop;
  return arrangementQueue_.push(snapshot);
}

bool GenerativeEngine::arrangementEnabled() const {
  return arrangementEnabled_.load(std::memory_order_relaxed);
}

void GenerativeEngine::applyArrangementScene() {
  if (arrangement_.count <= 0) {
    return;
  }
  const Scene& scene = arrangement_.scenes[std::max(0, std::min(arrangement_.count - 1, sceneIndex_))];
  section_ = std::max(0, std::min(4, scene.section));
  sectionBarsLeft_ = std::max(1, scene.bars - barsIntoScene_);
  sectionIndex_.store(section_, std::memory_order_relaxed);
  sectionBarsLeftOut_.store(sectionBarsLeft_, std::memory_order_relaxed);
  sceneIndexOut_.store(sceneIndex_, std::memory_order_relaxed);
  sceneBarsOut_.store(barsIntoScene_, std::memory_order_relaxed);
}

void GenerativeEngine::publishMotif(int voice) {
  const VoiceState& state = states_[voice];
  const size_t index = static_cast<size_t>(voice);
  motifIdOut_[index].store(static_cast<int>(state.motifId),
                           std::memory_order_relaxed);
  motifGenOut_[index].store(state.motifGeneration, std::memory_order_relaxed);
  motifRepriseOut_[index].store(state.reprise ? 1 : 0,
                                std::memory_order_relaxed);
}

float GenerativeEngine::effectiveDensity() const {
  return std::max(0.05f, std::min(1.0f,
                                  intent_.density *
                                      densityScale_.load(
                                          std::memory_order_relaxed)));
}

float GenerativeEngine::effectiveEnergy() const {
  return std::max(0.05f, std::min(1.0f,
                                  intent_.energy *
                                      energyScale_.load(
                                          std::memory_order_relaxed)));
}

void GenerativeEngine::setGenerating(bool generating) {
  generating_.store(generating, std::memory_order_relaxed);
}

void GenerativeEngine::setRunning(bool running) {
  running_.store(running, std::memory_order_relaxed);
}

void GenerativeEngine::setSeed(uint32_t seed) {
  requestedSeed_.store(seed == 0 ? 0x5eed1234u : seed, std::memory_order_relaxed);
  seed_.store(seed == 0 ? 0x5eed1234u : seed, std::memory_order_relaxed);
  reseed_.store(true, std::memory_order_release);
}

void GenerativeEngine::regenerate() {
  // Deterministic seed sequence derived from the current one.
  uint32_t next = seed_.load(std::memory_order_relaxed) * 1664525u + 1013904223u;
  setSeed(next);
}

void GenerativeEngine::setTempo(double bpm) {
  tempo_.store(std::max(30.0, std::min(300.0, bpm)), std::memory_order_relaxed);
}

void GenerativeEngine::drainControls() {
  MusicalIntent incoming;
  bool haveNew = false;
  while (intentQueue_.pop(&incoming)) {
    intent_ = incoming;
    haveNew = true;
  }  if (haveNew) {
    intent_.density = clamp01(intent_.density);
    intent_.energy = clamp01(intent_.energy);
    intent_.complexity = clamp01(intent_.complexity);
    intent_.stability = clamp01(intent_.stability);
    intent_.evolution = clamp01(intent_.evolution);
    intent_.swing = std::max(0.0f, std::min(0.6f, intent_.swing));
    intent_.harmonicDrift = clamp01(intent_.harmonicDrift);
    intent_.stepsPerBeat = std::max(1, std::min(8, intent_.stepsPerBeat));
    intent_.patternBars = std::max(1, std::min(8, intent_.patternBars));
    samplesPerStep_ = sampleRate_ * 60.0 / (std::max(30.0, tempo_.load()) *
                              static_cast<double>(intent_.stepsPerBeat));
  }

  if (reseed_.exchange(false, std::memory_order_acquire)) {
    activeSeed_ = requestedSeed_.load(std::memory_order_relaxed);
    reset();
  }

  ArrangementSnapshot incomingArrangement;
  bool haveArrangement = false;
  while (arrangementQueue_.pop(&incomingArrangement)) {
    arrangement_ = incomingArrangement;
    haveArrangement = true;
  }
  if (haveArrangement) {
    arrangementEnabled_.store(arrangement_.enabled, std::memory_order_relaxed);
    sceneCountOut_.store(arrangement_.count, std::memory_order_relaxed);
    sceneIndex_ = 0;
    barsIntoScene_ = 0;
    if (arrangement_.enabled && arrangement_.count > 0) {
      applyArrangementScene();
    }
  }
}

int GenerativeEngine::pulsesForRole(int role) const {
  const float density = effectiveDensity();
  switch (static_cast<VoiceRole>(role)) {
    case VoiceRole::Bass: return 2 + static_cast<int>(density * 6.0f);
    case VoiceRole::Percussion: return 2 + static_cast<int>(density * 10.0f);
    case VoiceRole::Chord: return 1;
    case VoiceRole::Drone: return 1;
    case VoiceRole::Texture: return 2;
    default: return 2 + static_cast<int>(density * 6.0f);
  }
}

int GenerativeEngine::pitchForVoice(int voice, int role, const DspParameters& params,
                                    VoiceState& state) {
  const int size = scaleSize(intent_.scale);
  const int base = intent_.rootNote;

  switch (static_cast<VoiceRole>(role)) {
    case VoiceRole::Bass:
      return base - 12 + scaleDegree(intent_.scale, harmonicRoot_) +
             (state.rng.chance(0.25f) ? 12 : 0);

    case VoiceRole::Chord:
      return base + scaleDegree(intent_.scale, harmonicRoot_ + 2);

    case VoiceRole::Drone:
      return base + scaleDegree(intent_.scale, harmonicRoot_);

    case VoiceRole::Texture:
      return base + 12 + scaleDegree(intent_.scale, state.rng.range(0, size - 1));

    case VoiceRole::Percussion: {
      // Keep percussion near its natural register so the drum models behave.
      switch (params.model) {
        case 13: return 36;  // bass drum
        case 14: return 45;  // snare
        case 15: return 60;  // hi-hat
        default: return 48 + (voice % 3) * 4;
      }
    }

    case VoiceRole::Lead:
      return base + 12 + scaleDegree(intent_.scale, state.motif[state.motifPos] +
                                                       harmonicRoot_);

    case VoiceRole::Experimental:
      return base + 12 * state.rng.range(-1, 1) +
             scaleDegree(intent_.scale, state.rng.range(0, size + 2));

    case VoiceRole::Melody:
    default:
      return base + scaleDegree(intent_.scale, state.motif[state.motifPos] + harmonicRoot_);
  }
}

void GenerativeEngine::render(VoiceManager& voices, int numSamples) {
  drainControls();

  samplesPerStep_ = sampleRate_ * 60.0 / (std::max(30.0, tempo_.load(std::memory_order_relaxed)) *
                            static_cast<double>(intent_.stepsPerBeat));

  const bool running = running_.load(std::memory_order_relaxed) &&
                       generating_.load(std::memory_order_relaxed);
  if (!running) {
    stepPhase_.store(0.0f, std::memory_order_relaxed);
    wasRunning_ = false;
    updateActivity(numSamples);
    return;
  }

  if (!wasRunning_) {
    samplesToNextStep_ = 0.0;  // start hard on the downbeat
    wasRunning_ = true;
  }

  double position = 0.0;
  int guard = 0;
  while (position < static_cast<double>(numSamples) && guard++ < 512) {
    if (samplesToNextStep_ <= 0.0) {
      const int offset = std::max(0, std::min(numSamples - 1,
                                              static_cast<int>(std::lround(position))));
      fireStep(voices, offset);
      samplesToNextStep_ += samplesPerStep_;
    }
    const double remaining = static_cast<double>(numSamples) - position;
    const double advance = std::min(samplesToNextStep_, remaining);
    position += advance;
    samplesToNextStep_ -= advance;
  }

  const float phase = static_cast<float>(
      1.0 - samplesToNextStep_ / std::max(1.0, samplesPerStep_));
  stepPhase_.store(std::max(0.0f, std::min(1.0f, phase)),
                   std::memory_order_relaxed);
  updateActivity(numSamples);
}

void GenerativeEngine::fireStep(VoiceManager& voices, int sampleOffset) {
  const int stepsPerBar = intent_.stepsPerBeat * 4;
  if (globalStep_ % stepsPerBar == 0) {
    onBar();
  }

  for (int v = 0; v < kMaxVoices; ++v) {
    fireVoice(v, voices, sampleOffset);
  }

  currentStep_.store(static_cast<int>(globalStep_ % stepsPerBar),
                     std::memory_order_relaxed);
  ++globalStep_;
}

void GenerativeEngine::fireVoice(int voice, VoiceManager& voices, int sampleOffset) {
  VoiceState& state = states_[voice];
  VoiceInstance& instance = voices.voice(voice);
  const DspParameters& params = instance.audioParameters();
  if (!params.enabled) {
    return;
  }

  const auto role = static_cast<VoiceRole>(params.role);
  const int stepsPerBar = intent_.stepsPerBeat * 4;
  const int stepInBar = static_cast<int>(globalStep_ % stepsPerBar);
  const int localStep = static_cast<int>(globalStep_ % std::max(1, state.patternLength));
  const double stepSeconds =
      60.0 / (std::max(30.0, tempo_.load(std::memory_order_relaxed)) *
              static_cast<double>(intent_.stepsPerBeat));

  const float density = effectiveDensity();
  const float energy = effectiveEnergy();
  const float baseVelocity = 0.45f + 0.45f * energy;
  const bool downbeat = stepInBar == 0;

  auto emit = [&](float note, float velocity, double steps, bool held) {
    const float duration = held ? 0.0f : static_cast<float>(steps * stepSeconds);
    instance.noteOn(note, std::max(0.05f, std::min(1.0f, velocity)), duration,
                    sampleOffset);
    state.activity = std::max(state.activity, velocity);
    notesEmitted_.fetch_add(1, std::memory_order_relaxed);

    if (noteCallback_) {
      NoteRecord record;
      record.voice = voice;
      record.note = static_cast<int>(std::lround(note));
      record.velocity = std::max(0.05f, std::min(1.0f, velocity));
      record.startBeats = static_cast<double>(globalStep_) /
                          static_cast<double>(std::max(1, intent_.stepsPerBeat));
      record.durationBeats = held ? 4.0 : std::max(0.25, steps);
      noteCallback_(record);
    }
  };

  switch (role) {
    case VoiceRole::Drone: {
      if (stepInBar == 0) {
        const int pitch = pitchForVoice(voice, params.role, params, state);
        emit(static_cast<float>(pitch), 0.35f + 0.25f * energy, 0.0, true);
      }
      break;
    }

    case VoiceRole::Texture: {
      state.patternLength = 64;
      if (localStep == 0 && state.rng.chance(0.35f + 0.5f * density)) {
        const int pitch = pitchForVoice(voice, params.role, params, state);
        emit(static_cast<float>(pitch), baseVelocity * 0.7f,
             static_cast<double>(intent_.stepsPerBeat) * 2.0, false);
      }
      break;
    }

    case VoiceRole::Bass: {
      const int pulses = 2 + static_cast<int>(density * 6.0f);
      if (euclideanStep(pulses, 16, localStep, state.rotation)) {
        const int pitch = pitchForVoice(voice, params.role, params, state);
        emit(static_cast<float>(pitch),
             baseVelocity + (downbeat ? 0.15f : 0.0f), 0.9, false);
      }
      break;
    }

    case VoiceRole::Chord: {
      if (stepInBar % 8 == 0) {
        const int pitch = pitchForVoice(voice, params.role, params, state);
        emit(static_cast<float>(pitch), 0.45f + 0.3f * energy, 2.5, false);
      }
      break;
    }

    case VoiceRole::Percussion: {
      const int pulses = 2 + static_cast<int>(density * 10.0f);
      const int length = state.patternLength % 2 == 0 ? state.patternLength : 16;
      if (euclideanStep(pulses, length, localStep, state.rotation)) {
        const int pitch = pitchForVoice(voice, params.role, params, state);
        const bool accent = (localStep % 4) == 0;
        emit(static_cast<float>(pitch),
             baseVelocity + (accent ? 0.2f : -0.1f), 0.4, false);
      }
      break;
    }

    case VoiceRole::Lead:
    case VoiceRole::Melody:
    default: {
      const bool sixteenth = intent_.complexity > 0.6f;
      const int stride = sixteenth ? 1 : 2;
      if (localStep % stride != 0) {
        break;
      }
      // Advance through the motif on every eligible step so the rhythm is
      // stable even when notes are skipped by density.
      const int pitch = pitchForVoice(voice, params.role, params, state);
      const bool rest =
          state.rng.chance(1.0f - (0.35f + 0.6f * density));
      if (!rest) {
        emit(static_cast<float>(pitch),
             baseVelocity + (downbeat ? 0.1f : 0.0f), 0.8, false);
      }
      state.motifPos = (state.motifPos + 1) % state.motifLength;
      break;
    }
  }
}

void GenerativeEngine::onBar() {
  ++barCount_;
  currentBar_.store(barCount_, std::memory_order_relaxed);

  updateEvolution();

  const int size = scaleSize(intent_.scale);
  if (barCount_ % 4 == 0 && states_[0].rng.chance(intent_.harmonicDrift)) {
    harmonicRoot_ = (harmonicRoot_ + states_[0].rng.range(1, 2)) % size;
  }

  const int evolutionPeriod = std::max(1, intent_.patternBars);
  if (barCount_ % evolutionPeriod == 0) {
    evolvePatterns();
  }
}

void GenerativeEngine::updateEvolution() {
  const double bpm = std::max(30.0, tempo_.load(std::memory_order_relaxed));
  const double barSeconds = 240.0 / bpm;  // 16 sixteenth steps per bar
  arcBars_ = std::max(1.0, arcMinutes_.load(std::memory_order_relaxed) * 60.0 /
                               barSeconds);

  const double position =
      std::fmod(static_cast<double>(barCount_) / arcBars_, 1.0);
  arcProgress_.store(static_cast<float>(position), std::memory_order_relaxed);

  if (arrangement_.enabled && arrangement_.count > 0) {
    ++barsIntoScene_;
    sceneBarsOut_.store(barsIntoScene_, std::memory_order_relaxed);
    if (barsIntoScene_ >= arrangement_.scenes[sceneIndex_].bars) {
      barsIntoScene_ = 0;
      if (sceneIndex_ + 1 < arrangement_.count) {
        ++sceneIndex_;
      } else if (arrangement_.loop) {
        sceneIndex_ = 0;
      }
      applyArrangementScene();
    }
    sceneIndexOut_.store(sceneIndex_, std::memory_order_relaxed);
  } else if (--sectionBarsLeft_ <= 0) {
    nextSection();
  }

  // Slow long-form arc: quiet at the edges of the cycle, fullest mid-arc.
  const float arcCurve = static_cast<float>(
      0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * position));

  static const float kSectionDensity[5] = {0.45f, 0.95f, 1.25f, 0.40f, 0.80f};
  static const float kSectionEnergy[5] = {0.35f, 0.75f, 1.10f, 0.30f, 0.65f};
  const int section = std::max(0, std::min(4, section_));

  const float density = kSectionDensity[section] * (0.70f + 0.55f * arcCurve);
  const float energy = kSectionEnergy[section] * (0.65f + 0.60f * arcCurve);

  densityScale_.store(std::max(0.25f, std::min(1.6f, density)),
                      std::memory_order_relaxed);
  energyScale_.store(std::max(0.25f, std::min(1.6f, energy)),
                     std::memory_order_relaxed);
  sectionIndex_.store(section, std::memory_order_relaxed);
  sectionBarsLeftOut_.store(sectionBarsLeft_, std::memory_order_relaxed);
}

void GenerativeEngine::nextSection() {
  Rng& rng = states_[0].rng;
  const float structure = structure_.load(std::memory_order_relaxed);

  // Biased random walk through the section types. Low structure lingers in
  // development; high structure reaches for climaxes and breakdowns.
  const float climaxWeight = 0.08f + 0.34f * structure;
  const float driftWeight = 0.10f + 0.24f * structure;
  const float developmentWeight = 0.46f - 0.18f * structure;
  const float emergenceWeight = 0.18f - 0.08f * structure;
  const float returnWeight = 0.16f;
  const float total = climaxWeight + driftWeight + developmentWeight +
                      emergenceWeight + returnWeight;

  float pick = rng.uniform() * total;
  int next = 1;
  if ((pick -= climaxWeight) < 0.0f) {
    next = 2;
  } else if ((pick -= driftWeight) < 0.0f) {
    next = 3;
  } else if ((pick -= developmentWeight) < 0.0f) {
    next = 1;
  } else if ((pick -= emergenceWeight) < 0.0f) {
    next = 0;
  } else {
    next = 4;
  }

  if (next == section_ && rng.chance(0.6f)) {
    next = (next + rng.range(1, 4)) % 5;
  }

  section_ = next;
  const float lengthScale = 1.25f - 0.6f * structure;
  sectionBarsLeft_ = std::max(
      4, static_cast<int>((8.0f + static_cast<float>(rng.range(0, 16))) *
                          lengthScale));
}


void GenerativeEngine::evolvePatterns() {
  for (int v = 0; v < kMaxVoices; ++v) {
    VoiceState& state = states_[v];
    const float mutation = 0.05f + 0.85f * intent_.evolution;
    if (!state.rng.chance(mutation)) {
      continue;
    }

    const uint32_t previousId = state.motifId;

    // Motif mutation: small interval moves keep the lineage recognisable.
    const int index = state.rng.range(0, state.motifLength - 1);
    state.motif[index] += state.rng.range(-1, 1);
    state.motif[index] = std::max(-4, std::min(9, state.motif[index]));

    // Rhythmic mutation.
    state.pulses = std::max(1, std::min(16, state.pulses + state.rng.range(-1, 1)));
    if (state.rng.chance(0.35f)) {
      state.rotation = (state.rotation + state.rng.range(0, 3)) % 16;
    }
    if (state.rng.chance(0.15f)) {
      state.octave = (state.octave + 12) % 36;
    }

    // Stability: pull the motif back towards its original shape.
    if (intent_.stability > 0.5f) {
      state.motif[index] = static_cast<int>(
          std::lround(state.motif[index] * (1.0f - 0.5f * (intent_.stability - 0.5f))));
    }

    // M3 musical memory: every accepted mutation is a new generation. The
    // memory control can instead reprise an older motif from the lineage.
    state.motifGeneration = state.motifGeneration + 1;
    state.reprise = false;

    const float memory = memory_.load(std::memory_order_relaxed);
    if (memory > 0.01f && state.memoryCount > 0 &&
        state.rng.chance(memory * 0.30f)) {
      const int pick = state.rng.range(0, state.memoryCount - 1);
      const StoredMotif& recalled = state.memory[pick];
      for (int k = 0; k < 8; ++k) {
        state.motif[k] = recalled.degrees[k];
      }
      state.motifGeneration = recalled.generation + 1;
      state.reprise = true;
    }

    state.motifId = nextMotifId_++;
    state.motifParent = previousId;

    StoredMotif& slot = state.memory[state.memoryWrite];
    slot.id = state.motifId;
    slot.generation = state.motifGeneration;
    slot.length = state.motifLength;
    for (int k = 0; k < 8; ++k) {
      slot.degrees[k] = state.motif[k];
    }
    state.memoryWrite = (state.memoryWrite + 1) % 6;
    state.memoryCount = std::min(6, state.memoryCount + 1);
    publishMotif(v);
  }

  // Keep pattern lengths bounded and musically useful (polymeter happens
  // through the per-voice seeds, not runaway growth).
  for (auto& state : states_) {
    state.patternLength = std::max(4, std::min(64, state.patternLength));
  }
}

void GenerativeEngine::updateActivity(int numSamples) {
  const float decay =
      std::exp(-static_cast<float>(numSamples) /
               (0.28f * static_cast<float>(sampleRate_)));
  for (int v = 0; v < kMaxVoices; ++v) {
    VoiceState& state = states_[v];
    state.activity *= decay;
    activity_[static_cast<size_t>(v)].store(state.activity,
                                            std::memory_order_relaxed);
  }
}

}  // namespace acna
