#include "DSP/PlaitsAdapter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "plaits/dsp/voice.h"
#include "stmlib/utils/buffer_allocator.h"

namespace acna {
namespace {

float clamp01(float v) {
  return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

}  // namespace

PlaitsAdapter::PlaitsAdapter()
    : ramBlock_(kRamBlockSize, 0),
      ringOut_(kRingSize, 0.0f),
      ringAux_(kRingSize, 0.0f) {
  voice_ = std::make_unique<plaits::Voice>();
  patch_ = std::make_unique<plaits::Patch>();
  modulations_ = std::make_unique<plaits::Modulations>();
  allocator_ =
      std::make_unique<stmlib::BufferAllocator>(ramBlock_.data(), ramBlock_.size());

  std::memset(patch_.get(), 0, sizeof(plaits::Patch));
  std::memset(modulations_.get(), 0, sizeof(plaits::Modulations));

  patch_->note = pitch_;
  patch_->harmonics = harmonics_;
  patch_->timbre = timbre_;
  patch_->morph = morph_;
  patch_->decay = decay_;
  patch_->lpg_colour = lpgColour_;
  patch_->frequency_modulation_amount = 0.0f;
  patch_->timbre_modulation_amount = 0.0f;
  patch_->morph_modulation_amount = 0.0f;
  patch_->engine = static_cast<float>(modelInfo(model_).engineSlot);

  modulations_->trigger_patched = true;

  voice_->Init(allocator_.get());
}

PlaitsAdapter::~PlaitsAdapter() = default;

void PlaitsAdapter::prepare(double hostSampleRate) {
  hostSampleRate_ = std::max(8000.0, std::min(384000.0, hostSampleRate));
  sourceIncrement_ = kEngineClockRate / hostSampleRate_;
  reset();
}

void PlaitsAdapter::reset() {
  std::fill(ringOut_.begin(), ringOut_.end(), 0.0f);
  std::fill(ringAux_.begin(), ringAux_.end(), 0.0f);
  nextInternalIndex_ = 0;
  sourcePosition_ = 0.0;
  gateOpen_ = false;
  modulations_->trigger = 0.0f;

  voice_->Init(allocator_.get());
}

void PlaitsAdapter::setModel(int model) {
  model_ = std::max(0, std::min(kModelCount - 1, model));
  patch_->engine = static_cast<float>(modelInfo(model_).engineSlot);
}

void PlaitsAdapter::setGateMode(GateMode mode) {
  gateMode_ = mode;
  modulations_->trigger_patched = mode == GateMode::Enveloped;
}

void PlaitsAdapter::setGate(bool open) {
  gateOpen_ = open;
  modulations_->trigger = open ? 1.0f : 0.0f;
}

void PlaitsAdapter::setPitch(float midiNote) {
  pitch_ = std::max(-120.0f, std::min(150.0f, midiNote));
  patch_->note = pitch_;
}

void PlaitsAdapter::setHarmonics(float value) {
  harmonics_ = clamp01(value);
  patch_->harmonics = harmonics_;
}

void PlaitsAdapter::setTimbre(float value) {
  timbre_ = clamp01(value);
  patch_->timbre = timbre_;
}

void PlaitsAdapter::setMorph(float value) {
  morph_ = clamp01(value);
  patch_->morph = morph_;
}

void PlaitsAdapter::setDecay(float value) {
  decay_ = clamp01(value);
  patch_->decay = decay_;
}

void PlaitsAdapter::setLpgColour(float value) {
  lpgColour_ = clamp01(value);
  patch_->lpg_colour = lpgColour_;
}

void PlaitsAdapter::renderEngineBlock() {
  // 12 frames (plaits::kBlockSize) is the hardware control-rate block: envelope
  // coefficients in voice.cc are expressed per block of this size, so using it
  // keeps decay and LPG timing faithful to the instrument.
  constexpr int kBlock = static_cast<int>(plaits::kBlockSize);
  plaits::Voice::Frame frames[kBlock];

  voice_->Render(*patch_, *modulations_, frames, kBlock);

  constexpr int64_t kMask = kRingSize - 1;
  for (int i = 0; i < kBlock; ++i) {
    const int64_t slot = (nextInternalIndex_ + i) & kMask;
    // The upstream voice produces signed 16-bit frames. Scaling by 1/32768
    // gives a nominal [-1, 1] float signal.
    ringOut_[static_cast<size_t>(slot)] =
        static_cast<float>(frames[i].out) * (1.0f / 32768.0f);
    ringAux_[static_cast<size_t>(slot)] =
        static_cast<float>(frames[i].aux) * (1.0f / 32768.0f);
  }
  nextInternalIndex_ += kBlock;
}

void PlaitsAdapter::ensureInternalSample(int64_t absoluteIndex) {
  // Guard against a request that has already been overwritten by the ring.
  absoluteIndex = std::max(absoluteIndex, nextInternalIndex_ - (kRingSize - 2));
  while (nextInternalIndex_ <= absoluteIndex) {
    renderEngineBlock();
  }
}

float PlaitsAdapter::internalOut(int64_t absoluteIndex) const {
  constexpr int64_t kMask = kRingSize - 1;
  return ringOut_[static_cast<size_t>(absoluteIndex & kMask)];
}

float PlaitsAdapter::internalAux(int64_t absoluteIndex) const {
  constexpr int64_t kMask = kRingSize - 1;
  return ringAux_[static_cast<size_t>(absoluteIndex & kMask)];
}

void PlaitsAdapter::render(float* out, float* aux, int numFrames) {
  if (out == nullptr || numFrames <= 0) {
    return;
  }

  for (int i = 0; i < numFrames; ++i) {
    const int64_t index = static_cast<int64_t>(sourcePosition_);
    const float fraction =
        static_cast<float>(sourcePosition_ - static_cast<double>(index));

    ensureInternalSample(index + 1);

    const float outA = internalOut(index);
    const float outB = internalOut(index + 1);
    const float auxA = internalAux(index);
    const float auxB = internalAux(index + 1);

    out[i] = outA + (outB - outA) * fraction;
    if (aux != nullptr) {
      aux[i] = auxA + (auxB - auxA) * fraction;
    }

    sourcePosition_ += sourceIncrement_;
  }
}

}  // namespace acna
