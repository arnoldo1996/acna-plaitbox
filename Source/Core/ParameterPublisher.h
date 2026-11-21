#pragma once

#include <atomic>
#include <cstdint>

#include "Core/Types.h"

namespace acna {

// Everything the audio thread needs to render a voice. Plain data so that it
// can be published as a coherent snapshot.
struct DspParameters {
  int model = 0;
  int role = 0;  // acna::VoiceRole, published for the generator
  GateMode gateMode = GateMode::Enveloped;
  bool enabled = true;

  float harmonics = 0.5f;
  float timbre = 0.5f;
  float morph = 0.5f;
  float decay = 0.5f;
  float lpgColour = 0.5f;

  float level = 0.8f;
  float pan = 0.0f;
  float outSend = 1.0f;
  float auxSend = 1.0f;
};

// Seqlock based publisher: the control thread writes whole parameter blocks,
// the audio thread reads tear-free snapshots. Readers never block and never
// allocate; a read simply retries if the writer was interrupted mid-update.
//
// Every field is itself atomic. That is not needed for a single field (a float
// or int read is already indivisible in practice) but it removes the formal
// data race of a plain-memory seqlock, so the construct is well defined rather
// than merely well behaved. The sequence counter is what provides cross-field
// coherence: a snapshot is only accepted if the counter did not change across
// the read.
class ParameterPublisher {
 public:
  ParameterPublisher() = default;

  ParameterPublisher(const ParameterPublisher&) = delete;
  ParameterPublisher& operator=(const ParameterPublisher&) = delete;

  void store(const DspParameters& p) {
    const uint32_t seq = sequence_.load(std::memory_order_relaxed);
    sequence_.store(seq + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);

    model_.store(p.model, std::memory_order_relaxed);
    role_.store(p.role, std::memory_order_relaxed);
    gateMode_.store(static_cast<int32_t>(p.gateMode), std::memory_order_relaxed);
    enabled_.store(p.enabled ? 1 : 0, std::memory_order_relaxed);
    harmonics_.store(p.harmonics, std::memory_order_relaxed);
    timbre_.store(p.timbre, std::memory_order_relaxed);
    morph_.store(p.morph, std::memory_order_relaxed);
    decay_.store(p.decay, std::memory_order_relaxed);
    lpgColour_.store(p.lpgColour, std::memory_order_relaxed);
    level_.store(p.level, std::memory_order_relaxed);
    pan_.store(p.pan, std::memory_order_relaxed);
    outSend_.store(p.outSend, std::memory_order_relaxed);
    auxSend_.store(p.auxSend, std::memory_order_relaxed);

    std::atomic_thread_fence(std::memory_order_release);
    sequence_.store(seq + 2, std::memory_order_release);
  }

  // Returns the latest coherent snapshot. `cached` is updated in place and also
  // returned, so callers can hold the last good value for comparison.
  DspParameters load(DspParameters* cached) const {
    for (int attempt = 0; attempt < 16; ++attempt) {
      const uint32_t before = sequence_.load(std::memory_order_acquire);
      if ((before & 1u) != 0u) {
        continue;  // writer mid-update
      }
      std::atomic_thread_fence(std::memory_order_acquire);

      DspParameters p;
      p.model = model_.load(std::memory_order_relaxed);
      p.role = role_.load(std::memory_order_relaxed);
      p.gateMode =
          static_cast<GateMode>(gateMode_.load(std::memory_order_relaxed));
      p.enabled = enabled_.load(std::memory_order_relaxed) != 0;
      p.harmonics = harmonics_.load(std::memory_order_relaxed);
      p.timbre = timbre_.load(std::memory_order_relaxed);
      p.morph = morph_.load(std::memory_order_relaxed);
      p.decay = decay_.load(std::memory_order_relaxed);
      p.lpgColour = lpgColour_.load(std::memory_order_relaxed);
      p.level = level_.load(std::memory_order_relaxed);
      p.pan = pan_.load(std::memory_order_relaxed);
      p.outSend = outSend_.load(std::memory_order_relaxed);
      p.auxSend = auxSend_.load(std::memory_order_relaxed);

      std::atomic_thread_fence(std::memory_order_acquire);
      const uint32_t after = sequence_.load(std::memory_order_acquire);
      if (before == after) {
        *cached = p;
        return p;
      }
    }
    // Extremely unlikely: hand back the last known-good snapshot.
    return *cached;
  }

 private:
  std::atomic<uint32_t> sequence_{0};
  std::atomic<int32_t> model_{0};
  std::atomic<int32_t> role_{0};
  std::atomic<int32_t> gateMode_{0};
  std::atomic<int32_t> enabled_{1};
  std::atomic<float> harmonics_{0.5f};
  std::atomic<float> timbre_{0.5f};
  std::atomic<float> morph_{0.5f};
  std::atomic<float> decay_{0.5f};
  std::atomic<float> lpgColour_{0.5f};
  std::atomic<float> level_{0.8f};
  std::atomic<float> pan_{0.0f};
  std::atomic<float> outSend_{1.0f};
  std::atomic<float> auxSend_{1.0f};
};

}  // namespace acna
