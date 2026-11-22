#include "DSP/VoiceInstance.h"

#include <algorithm>
#include <cmath>

namespace acna {
namespace {

constexpr float kMinGateSeconds = 0.010f;   // 10 ms: covers the 1 ms trigger delay
constexpr float kMaxTailSeconds = 20.0f;    // hard cap on a decaying tail
constexpr float kSilenceThreshold = 3.0e-5f;
constexpr float kSilenceHoldSeconds = 0.2f;

float panGain(float pan, bool right) {
  const float angle = (pan + 1.0f) * 0.25f * 3.14159265358979f;
  return right ? std::sin(angle) : std::cos(angle);
}

bool differs(const DspParameters& a, const DspParameters& b) {
  return a.model != b.model || a.gateMode != b.gateMode ||
         a.enabled != b.enabled || a.harmonics != b.harmonics ||
         a.timbre != b.timbre || a.morph != b.morph || a.decay != b.decay ||
         a.lpgColour != b.lpgColour || a.level != b.level || a.pan != b.pan ||
         a.outSend != b.outSend || a.auxSend != b.auxSend;
}

DspParameters fromConfig(const VoiceConfig& config) {
  DspParameters p;
  p.model = config.model;
  p.role = static_cast<int>(config.role);
  p.gateMode = config.gateMode;
  p.enabled = config.enabled;
  p.harmonics = config.harmonics;
  p.timbre = config.timbre;
  p.morph = config.morph;
  p.decay = config.decay;
  p.lpgColour = config.lpgColour;
  p.level = config.level;
  p.pan = config.pan;
  p.outSend = config.outSend;
  p.auxSend = config.auxSend;
  return p;
}

}  // namespace

VoiceInstance::VoiceInstance() {
  config_.id = 0;
  publisher_.store(fromConfig(config_));

  // The DSP object is usable (at its default rate) before prepare(); publish an
  // initial snapshot so that the first render has well-defined parameters.
  audioParams_ = fromConfig(config_);
  applyToDsp(audioParams_);
  lastApplied_ = audioParams_;
  paramsValid_ = true;
}

void VoiceInstance::prepare(double sampleRate) {
  sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
  outBuffer_.assign(8192, 0.0f);
  auxBuffer_.assign(8192, 0.0f);
  dsp_.prepare(sampleRate_);
  reset();
}

void VoiceInstance::reset() {
  dsp_.reset();
  VoiceEvent event;
  while (events_.pop(&event)) {
  }
  gateOpen_.store(false, std::memory_order_release);
  active_.store(false, std::memory_order_release);
  peak_.store(0.0f, std::memory_order_relaxed);
  gateRemaining_ = 0;
  idleSamples_ = 0;
  levelSmoothed_ = 0.0f;
  samplesSinceStart_ = 0;
  paramsValid_ = false;
}

void VoiceInstance::setConfig(const VoiceConfig& config) {
  config_ = config;
  applyConfig();
}

void VoiceInstance::applyConfig() {
  publisher_.store(fromConfig(config_));
}

bool VoiceInstance::noteOn(float midiNote,
                           float velocity,
                           float durationSeconds,
                           int sampleOffset) {
  VoiceEvent event;
  event.type = VoiceEvent::Type::NoteOn;
  event.note = midiNote;
  event.velocity = velocity;
  event.duration = durationSeconds;
  event.sampleOffset = sampleOffset;
  if (!events_.push(event)) {
    droppedEvents_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  return true;
}

bool VoiceInstance::noteOff(int sampleOffset) {
  VoiceEvent event;
  event.type = VoiceEvent::Type::NoteOff;
  event.sampleOffset = sampleOffset;
  if (!events_.push(event)) {
    droppedEvents_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  return true;
}

bool VoiceInstance::allNotesOff(int sampleOffset) {
  VoiceEvent event;
  event.type = VoiceEvent::Type::AllNotesOff;
  event.sampleOffset = sampleOffset;
  if (!events_.push(event)) {
    droppedEvents_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  return true;
}

VoiceStatus VoiceInstance::status() const {
  VoiceStatus s;
  s.active = active();
  s.peak = peak();
  return s;
}

void VoiceInstance::applyToDsp(const DspParameters& parameters) {
  dsp_.setModel(parameters.model);
  dsp_.setGateMode(parameters.gateMode);
  dsp_.setHarmonics(parameters.harmonics);
  dsp_.setTimbre(parameters.timbre);
  dsp_.setMorph(parameters.morph);
  dsp_.setDecay(parameters.decay);
  dsp_.setLpgColour(parameters.lpgColour);
}

void VoiceInstance::syncParameters() {
  const DspParameters parameters = publisher_.load(&audioParams_);
  if (!paramsValid_ || differs(parameters, lastApplied_)) {
    applyToDsp(parameters);
    lastApplied_ = parameters;
    paramsValid_ = true;
  }
}

void VoiceInstance::handleEvent(const VoiceEvent& event) {
  switch (event.type) {
    case VoiceEvent::Type::NoteOn: {
      dsp_.setPitch(event.note);
      velocityGain_ =
          0.1f + 0.9f * std::max(0.0f, std::min(1.0f, event.velocity));

      dsp_.setGate(true);
      gateOpen_.store(true, std::memory_order_release);
      active_.store(true, std::memory_order_release);
      idleSamples_ = 0;
      samplesSinceStart_ = 0;

      if (audioParams_.gateMode == GateMode::Sustained) {
        gateRemaining_ = -1;
      } else if (event.duration > 0.0f) {
        const float seconds = std::max(event.duration, kMinGateSeconds);
        gateRemaining_ = std::max(1, static_cast<int>(seconds * sampleRate_));
      } else {
        gateRemaining_ = -1;
      }
      break;
    }
    case VoiceEvent::Type::NoteOff:
    case VoiceEvent::Type::AllNotesOff: {
      dsp_.setGate(false);
      gateOpen_.store(false, std::memory_order_release);
      gateRemaining_ = 0;
      idleSamples_ = 0;
      break;
    }
  }
}

void VoiceInstance::render(float* interleaved,
                           int numFrames,
                           int numChannels,
                           float gainLeft,
                           float gainRight) {
  if (numFrames <= 0) {
    return;
  }

  // ---- consume events, keeping their sample offsets ---------------------
  struct PendingEvent {
    VoiceEvent event;
    int offset = 0;
  };
  constexpr int kMaxEvents = 32;
  PendingEvent pending[kMaxEvents];
  int pendingCount = 0;

  VoiceEvent event;
  while (pendingCount < kMaxEvents && events_.pop(&event)) {
    pending[pendingCount].event = event;
    pending[pendingCount].offset =
        std::max(0, std::min(numFrames - 1, event.sampleOffset));
    ++pendingCount;
  }

  // Insertion sort: event counts are tiny and this keeps the audio path
  // allocation free.
  for (int i = 1; i < pendingCount; ++i) {
    PendingEvent key = pending[i];
    int j = i - 1;
    while (j >= 0 && pending[j].offset > key.offset) {
      pending[j + 1] = pending[j];
      --j;
    }
    pending[j + 1] = key;
  }

  // ---- adopt the latest parameter snapshot ------------------------------
  syncParameters();

  // ---- render, applying events at their exact sample position -----------
  blockPeak_ = 0.0f;
  int position = 0;
  for (int i = 0; i < pendingCount; ++i) {
    if (pending[i].offset > position) {
      renderChunk(interleaved, position, pending[i].offset - position, numChannels,
                  gainLeft, gainRight);
      position = pending[i].offset;
    }
    handleEvent(pending[i].event);
  }
  if (position < numFrames) {
    renderChunk(interleaved, position, numFrames - position, numChannels, gainLeft,
                gainRight);
  }

  peak_.store(blockPeak_, std::memory_order_relaxed);

  // ---- activity / tail handling ----------------------------------------
  if (!gateOpen_.load(std::memory_order_acquire)) {
    if (blockPeak_ > kSilenceThreshold) {
      idleSamples_ = 0;
    } else {
      idleSamples_ += numFrames;
      const bool silentLongEnough =
          idleSamples_ > static_cast<int>(kSilenceHoldSeconds * sampleRate_);
      const bool tailExpired =
          samplesSinceStart_ > static_cast<int64_t>(kMaxTailSeconds * sampleRate_);
      if (silentLongEnough || tailExpired) {
        active_.store(false, std::memory_order_release);
        blockPeak_ = 0.0f;
      }
    }
  } else {
    idleSamples_ = 0;
  }
}

void VoiceInstance::renderChunk(float* interleaved,
                                int startSample,
                                int numFrames,
                                int numChannels,
                                float gainLeft,
                                float gainRight) {
  if (!active_.load(std::memory_order_acquire) || numFrames <= 0) {
    return;
  }

  if (outBuffer_.size() < static_cast<size_t>(numFrames)) {
    outBuffer_.resize(static_cast<size_t>(numFrames), 0.0f);
    auxBuffer_.resize(static_cast<size_t>(numFrames), 0.0f);
  }

  // ---- gate timing ------------------------------------------------------
  if (gateRemaining_ > 0) {
    gateRemaining_ -= numFrames;
    if (gateRemaining_ <= 0) {
      gateRemaining_ = 0;
      dsp_.setGate(false);
      gateOpen_.store(false, std::memory_order_release);
    }
  }
  samplesSinceStart_ += numFrames;

  // ---- synthesis --------------------------------------------------------
  // Voices with no aux send skip the second resampler pass entirely.
  const bool useAux = audioParams_.auxSend > 1.0e-4f;
  dsp_.render(outBuffer_.data(), useAux ? auxBuffer_.data() : nullptr, numFrames);

  const float targetLevel =
      audioParams_.enabled ? std::max(0.0f, std::min(1.0f, audioParams_.level))
                           : 0.0f;
  // Sustained (drone) voices bypass the Plaits low-pass gate, so nothing in the
  // DSP closes them when the note ends. Apply a short mixer-level ramp instead:
  // droning continues while the gate is open and fades out on note-off.
  const bool sustained = audioParams_.gateMode == GateMode::Sustained;
  const float gatedLevel =
      (sustained && !gateOpen_.load(std::memory_order_acquire)) ? 0.0f : targetLevel;
  const float smoothing =
      1.0f - std::exp(-static_cast<float>(numFrames) /
                      (0.02f * static_cast<float>(sampleRate_)));
  levelSmoothed_ += (gatedLevel - levelSmoothed_) * smoothing;

  const float outSend = std::max(0.0f, std::min(1.0f, audioParams_.outSend));
  const float auxSend = std::max(0.0f, std::min(1.0f, audioParams_.auxSend));
  const float left = panGain(audioParams_.pan, false) * gainLeft;
  const float right = panGain(audioParams_.pan, true) * gainRight;

  for (int i = 0; i < numFrames; ++i) {
    const float mono =
        (outBuffer_[static_cast<size_t>(i)] * outSend +
         (useAux ? auxBuffer_[static_cast<size_t>(i)] * auxSend : 0.0f)) *
        levelSmoothed_ * velocityGain_;
    const size_t outIndex =
        static_cast<size_t>(startSample + i) * static_cast<size_t>(numChannels);
    interleaved[outIndex] += mono * left;
    if (numChannels > 1) {
      interleaved[outIndex + 1] += mono * right;
    }
    blockPeak_ = std::max(blockPeak_, std::fabs(mono));
  }
}

}  // namespace acna
