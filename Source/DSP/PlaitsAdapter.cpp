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

  buildResampler();
  voice_->Init(allocator_.get());
}

PlaitsAdapter::~PlaitsAdapter() = default;

void PlaitsAdapter::prepare(double hostSampleRate) {
  hostSampleRate_ = std::max(8000.0, std::min(384000.0, hostSampleRate));
  sourceIncrement_ = kEngineClockRate / hostSampleRate_;
  buildResampler();
  reset();
}

namespace {

// Zeroth-order modified Bessel function of the first kind, used by the Kaiser
// window. Power series is sufficient for the beta values used here.
double besselI0(double x) {
  double sum = 1.0;
  double term = 1.0;
  const double halfX = 0.5 * x;
  for (int k = 1; k < 32; ++k) {
    term *= (halfX / k) * (halfX / k);
    sum += term;
    if (term < 1.0e-12 * sum) {
      break;
    }
  }
  return sum;
}

double sinc(double x) {
  if (std::fabs(x) < 1.0e-9) {
    return 1.0;
  }
  const double pix = 3.14159265358979323846 * x;
  return std::sin(pix) / pix;
}

}  // namespace

void PlaitsAdapter::buildResampler() {
  constexpr int kTaps = kResamplerTaps;
  constexpr int kPhases = kResamplerPhases;
  constexpr double kKaiserBeta = 7.0;
  constexpr double kPassband = 0.92;  // fraction of the critical Nyquist

  // When the host rate is below the engine clock the engine must be band
  // limited to the *output* Nyquist frequency, otherwise resampling would fold
  // high partials back into the audible band.
  const double ratio = sourceIncrement_;
  const double cutoff = 0.5 * kPassband * (ratio > 1.0 ? 1.0 / ratio : 1.0);
  const double halfWidth = 0.5 * static_cast<double>(kTaps);

  kernel_.assign(static_cast<size_t>(kPhases + 1) * kTaps, 0.0f);

  for (int phase = 0; phase <= kPhases; ++phase) {
    const double fraction = static_cast<double>(phase) / kPhases;
    float* row = &kernel_[static_cast<size_t>(phase) * kTaps];
    double sum = 0.0;

    for (int tap = 0; tap < kTaps; ++tap) {
      // Distance in engine samples between the interpolation point and the
      // sample this tap reads. Tap 0 is the oldest sample in the window.
      const double distance =
          fraction - static_cast<double>(tap - (kTaps / 2 - 1));
      const double windowArg = distance / halfWidth;
      double h = 0.0;
      if (std::fabs(windowArg) < 1.0) {
        const double window =
            besselI0(kKaiserBeta * std::sqrt(1.0 - windowArg * windowArg)) /
            besselI0(kKaiserBeta);
        h = 2.0 * cutoff * sinc(2.0 * cutoff * distance) * window;
      }
      row[tap] = static_cast<float>(h);
      sum += h;
    }

    // Normalise each phase to unity DC gain.
    if (std::fabs(sum) > 1.0e-9) {
      const float scale = static_cast<float>(1.0 / sum);
      for (int tap = 0; tap < kTaps; ++tap) {
        row[tap] *= scale;
      }
    }
  }
}

void PlaitsAdapter::interpolate(int64_t index,
                                float fraction,
                                float* outValue,
                                float* auxValue) {
  constexpr int kTaps = kResamplerTaps;
  constexpr int kPhases = kResamplerPhases;
  constexpr int kHalf = kTaps / 2;

  const float phasePosition =
      std::max(0.0f, std::min(1.0f, fraction)) * static_cast<float>(kPhases);
  const int phase = std::min(kPhases, static_cast<int>(phasePosition));
  const float phaseFraction =
      phasePosition - static_cast<float>(phase);
  const int phaseNext = std::min(kPhases, phase + 1);

  const float* a = &kernel_[static_cast<size_t>(phase) * kTaps];
  const float* b = &kernel_[static_cast<size_t>(phaseNext) * kTaps];

  const int64_t first = index - (kHalf - 1);
  float sumOut = 0.0f;
  float sumAux = 0.0f;
  for (int tap = 0; tap < kTaps; ++tap) {
    const float coefficient = a[tap] + (b[tap] - a[tap]) * phaseFraction;
    const float s = internalOut(first + tap);
    const float sAux = internalAux(first + tap);
    sumOut += coefficient * s;
    sumAux += coefficient * sAux;
  }
  *outValue = sumOut;
  *auxValue = sumAux;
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
  plaits::Voice::FloatFrame frames[kBlock];

  voice_->RenderFloat(*patch_, *modulations_, frames, kBlock);

  constexpr int64_t kMask = kRingSize - 1;
  for (int i = 0; i < kBlock; ++i) {
    const int64_t slot = (nextInternalIndex_ + i) & kMask;
    ringOut_[static_cast<size_t>(slot)] = frames[i].out;
    ringAux_[static_cast<size_t>(slot)] = frames[i].aux;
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

void PlaitsAdapter::interpolateMain(int64_t index, float fraction, float* outValue) {
  constexpr int kTaps = kResamplerTaps;
  constexpr int kPhases = kResamplerPhases;
  constexpr int kHalf = kTaps / 2;

  const float phasePosition =
      std::max(0.0f, std::min(1.0f, fraction)) * static_cast<float>(kPhases);
  const int phase = std::min(kPhases, static_cast<int>(phasePosition));
  const float phaseFraction = phasePosition - static_cast<float>(phase);
  const int phaseNext = std::min(kPhases, phase + 1);

  const float* a = &kernel_[static_cast<size_t>(phase) * kTaps];
  const float* b = &kernel_[static_cast<size_t>(phaseNext) * kTaps];

  const int64_t first = index - (kHalf - 1);
  float sum = 0.0f;
  for (int tap = 0; tap < kTaps; ++tap) {
    const float coefficient = a[tap] + (b[tap] - a[tap]) * phaseFraction;
    sum += coefficient * internalOut(first + tap);
  }
  *outValue = sum;
}

void PlaitsAdapter::render(float* out, float* aux, int numFrames) {
  if (out == nullptr || numFrames <= 0) {
    return;
  }

  constexpr int kHalf = kResamplerTaps / 2;

  for (int i = 0; i < numFrames; ++i) {
    const int64_t index = static_cast<int64_t>(sourcePosition_);
    const float fraction =
        static_cast<float>(sourcePosition_ - static_cast<double>(index));

    ensureInternalSample(index + kHalf);

    float sampleOut = 0.0f;
    if (aux != nullptr) {
      float sampleAux = 0.0f;
      interpolate(index, fraction, &sampleOut, &sampleAux);
      aux[i] = sampleAux;
    } else {
      // Voices with no aux send skip the second kernel pass entirely.
      interpolateMain(index, fraction, &sampleOut);
    }
    out[i] = sampleOut;

    sourcePosition_ += sourceIncrement_;
  }
}

}  // namespace acna
