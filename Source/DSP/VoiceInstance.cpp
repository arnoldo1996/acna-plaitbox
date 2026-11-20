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

}  // namespace

VoiceInstance::VoiceInstance() {
  applyConfig();
}

void VoiceInstance::prepare(double sampleRate) {
  sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
  outBuffer_.assign(4096, 0.0f);
  auxBuffer_.assign(4096, 0.0f);
  dsp_.prepare(sampleRate_);
  applyConfig();
  reset();
}

void VoiceInstance::reset() {
  dsp_.reset();
  gateOpen_ = false;
  active_ = false;
  gateRemaining_ = 0;
  idleSamples_ = 0;
  levelSmoothed_ = 0.0f;
  peak_ = 0.0f;
  samplesSinceStart_ = 0;
}

void VoiceInstance::setConfig(const VoiceConfig& config) {
  config_ = config;
  applyConfig();
}

void VoiceInstance::applyConfig() {
  dsp_.setModel(config_.model);
  dsp_.setGateMode(config_.gateMode);
  dsp_.setPitch(config_.pitch);
  dsp_.setHarmonics(config_.harmonics);
  dsp_.setTimbre(config_.timbre);
  dsp_.setMorph(config_.morph);
  dsp_.setDecay(config_.decay);
  dsp_.setLpgColour(config_.lpgColour);
}

void VoiceInstance::noteOn(float midiNote, float velocity, float durationSeconds) {
  config_.pitch = midiNote;
  dsp_.setPitch(midiNote);
  velocityGain_ = 0.1f + 0.9f * std::max(0.0f, std::min(1.0f, velocity));

  dsp_.setGate(true);
  gateOpen_ = true;
  active_ = true;
  idleSamples_ = 0;
  samplesSinceStart_ = 0;

  if (config_.gateMode == GateMode::Sustained) {
    gateRemaining_ = -1;
  } else if (durationSeconds > 0.0f) {
    const float seconds = std::max(durationSeconds, kMinGateSeconds);
    gateRemaining_ = std::max(1, static_cast<int>(seconds * sampleRate_));
  } else {
    gateRemaining_ = -1;
  }
}

void VoiceInstance::noteOff() {
  if (!gateOpen_) {
    return;
  }
  dsp_.setGate(false);
  gateOpen_ = false;
  gateRemaining_ = 0;
  idleSamples_ = 0;
}

VoiceStatus VoiceInstance::status() const {
  VoiceStatus s;
  s.active = active_;
  s.peak = peak_;
  return s;
}

void VoiceInstance::render(float* interleaved,
                           int numFrames,
                           int numChannels,
                           float gainLeft,
                           float gainRight) {
  if (!active_ || numFrames <= 0) {
    peak_ = 0.0f;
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
      gateOpen_ = false;
    }
  }
  samplesSinceStart_ += numFrames;

  // ---- synthesis --------------------------------------------------------
  dsp_.render(outBuffer_.data(), auxBuffer_.data(), numFrames);

  const float targetLevel =
      config_.enabled ? std::max(0.0f, std::min(1.0f, config_.level)) : 0.0f;
  const float smoothing =
      1.0f - std::exp(-static_cast<float>(numFrames) /
                      (0.02f * static_cast<float>(sampleRate_)));
  levelSmoothed_ += (targetLevel - levelSmoothed_) * smoothing;

  const float outSend = std::max(0.0f, std::min(1.0f, config_.outSend));
  const float auxSend = std::max(0.0f, std::min(1.0f, config_.auxSend));
  const float left = panGain(config_.pan, false) * gainLeft;
  const float right = panGain(config_.pan, true) * gainRight;

  float blockPeak = 0.0f;
  for (int i = 0; i < numFrames; ++i) {
    const float mono =
        (outBuffer_[static_cast<size_t>(i)] * outSend +
         auxBuffer_[static_cast<size_t>(i)] * auxSend) *
        levelSmoothed_ * velocityGain_;
    interleaved[static_cast<size_t>(i) * numChannels + 0] += mono * left;
    if (numChannels > 1) {
      interleaved[static_cast<size_t>(i) * numChannels + 1] += mono * right;
    }
    blockPeak = std::max(blockPeak, std::fabs(mono));
  }
  peak_ = blockPeak;

  // ---- activity / tail handling ----------------------------------------
  if (!gateOpen_) {
    if (blockPeak > kSilenceThreshold) {
      idleSamples_ = 0;
    } else {
      idleSamples_ += numFrames;
      const bool silentLongEnough =
          idleSamples_ > static_cast<int>(kSilenceHoldSeconds * sampleRate_);
      const bool tailExpired =
          samplesSinceStart_ >
          static_cast<int64_t>(kMaxTailSeconds * sampleRate_);
      if (silentLongEnough || tailExpired) {
        active_ = false;
        peak_ = 0.0f;
      }
    }
  } else {
    idleSamples_ = 0;
  }
}

}  // namespace acna
