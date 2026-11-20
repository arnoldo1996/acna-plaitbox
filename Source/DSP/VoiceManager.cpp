#include "DSP/VoiceManager.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace acna {
namespace {

float panGain(float pan, bool right) {
  const float angle = (pan + 1.0f) * 0.25f * 3.14159265358979f;
  return right ? std::sin(angle) : std::cos(angle);
}

}  // namespace

VoiceManager::VoiceManager() {
  voices_.reserve(kMaxVoices);
  for (int i = 0; i < kMaxVoices; ++i) {
    muted_[i].store(false);
    soloed_[i].store(false);
  }

  for (int i = 0; i < kMaxVoices; ++i) {
    auto voice = std::make_unique<VoiceInstance>();
    VoiceConfig config;
    config.id = i;
    config.pan = 0.0f;
    voice->setConfig(config);
    voices_.push_back(std::move(voice));
  }
}

void VoiceManager::prepare(double sampleRate) {
  sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
  for (auto& voice : voices_) {
    voice->prepare(sampleRate_);
  }
  peak_.store(0.0f, std::memory_order_relaxed);
}

void VoiceManager::reset() {
  for (auto& voice : voices_) {
    voice->reset();
  }
  peak_.store(0.0f, std::memory_order_relaxed);
}

VoiceInstance& VoiceManager::voice(int index) {
  const int clamped =
      std::max(0, std::min(static_cast<int>(voices_.size()) - 1, index));
  return *voices_[static_cast<size_t>(clamped)];
}

const VoiceInstance& VoiceManager::voice(int index) const {
  const int clamped =
      std::max(0, std::min(static_cast<int>(voices_.size()) - 1, index));
  return *voices_[static_cast<size_t>(clamped)];
}

void VoiceManager::setMute(int index, bool muted) {
  if (index >= 0 && index < static_cast<int>(kMaxVoices)) {
    muted_[static_cast<size_t>(index)].store(muted, std::memory_order_release);
  }
}

void VoiceManager::setSolo(int index, bool soloed) {
  if (index >= 0 && index < static_cast<int>(kMaxVoices)) {
    soloed_[static_cast<size_t>(index)].store(soloed, std::memory_order_release);
  }
}

bool VoiceManager::isAudible(int index) const {
  if (index < 0 || index >= static_cast<int>(voices_.size())) {
    return false;
  }
  bool anySolo = false;
  for (const auto& s : soloed_) {
    anySolo = anySolo || s.load(std::memory_order_acquire);
  }
  const size_t i = static_cast<size_t>(index);
  if (muted_[i].load(std::memory_order_acquire)) {
    return false;
  }
  return anySolo ? soloed_[i].load(std::memory_order_acquire) : true;
}

void VoiceManager::render(float* interleaved, int numFrames, int numChannels) {
  if (interleaved == nullptr || numFrames <= 0) {
    return;
  }
  std::memset(interleaved, 0,
              static_cast<size_t>(numFrames) * static_cast<size_t>(numChannels) *
                  sizeof(float));

  float blockPeak = 0.0f;
  for (int i = 0; i < static_cast<int>(voices_.size()); ++i) {
    VoiceInstance& v = *voices_[static_cast<size_t>(i)];
    // Voices must still render when silent-but-active so that queued events are
    // consumed and tails are tracked. Inactive voices are cheap: the instance
    // returns immediately after draining its queue.
    const bool audible = isAudible(i);
    const float pan = v.currentPan();
    const float left = panGain(pan, false) * (audible ? 1.0f : 0.0f);
    const float right = panGain(pan, true) * (audible ? 1.0f : 0.0f);
    v.render(interleaved, numFrames, numChannels, left, right);
    blockPeak = std::max(blockPeak, v.peak());
  }
  peak_.store(blockPeak, std::memory_order_relaxed);
}

int VoiceManager::activeVoiceCount() const {
  int count = 0;
  for (const auto& voice : voices_) {
    if (voice->active()) {
      ++count;
    }
  }
  return count;
}

}  // namespace acna
