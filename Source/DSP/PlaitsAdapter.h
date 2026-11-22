#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "Core/Types.h"

// Keep the vendored Plaits types out of the public ACNA headers so that the
// rest of the engine depends on the adapter contract, not on upstream
// internals.
namespace plaits {
class Voice;
struct Patch;
struct Modulations;
}  // namespace plaits

namespace stmlib {
class BufferAllocator;
}

namespace acna {

// Adapter between one ACNA voice and one upstream Plaits synthesis instance.
//
// Responsibilities:
//   * Own the Plaits voice and its shared RAM block.
//   * Map ACNA parameters (model, pitch, harmonics, timbre, morph, decay,
//     LPG colour, gate) onto Plaits' Patch/Modulations structure.
//   * Run the engine at its native 48 kHz clock and resample to the host rate.
//   * Convert the engine's 16-bit frame output to float and expose the main
//     and auxiliary outputs separately.
//
// The adapter is not thread safe. It is owned by the audio thread via
// VoiceInstance.
class PlaitsAdapter {
 public:
  PlaitsAdapter();
  ~PlaitsAdapter();

  PlaitsAdapter(const PlaitsAdapter&) = delete;
  PlaitsAdapter& operator=(const PlaitsAdapter&) = delete;

  // Prepares the adapter for a host sample rate. Safe to call repeatedly.
  void prepare(double hostSampleRate);

  // Silences the engine and clears the resampling history. Keeps parameters.
  void reset();

  void setModel(int model);
  int model() const { return model_; }

  void setGateMode(GateMode mode);
  GateMode gateMode() const { return gateMode_; }

  // Gate state for enveloped voices. Rising edges retrigger the internal
  // decay envelope and low-pass gate, exactly as on the hardware.
  void setGate(bool open);
  bool gate() const { return gateOpen_; }

  void setPitch(float midiNote);
  void setHarmonics(float value);
  void setTimbre(float value);
  void setMorph(float value);
  void setDecay(float value);
  void setLpgColour(float value);

  float pitch() const { return pitch_; }

  // Renders `numFrames` mono samples at the host sample rate.
  // `out` receives the main output, `aux` the auxiliary output. Both buffers
  // must hold at least `numFrames` floats. The engine output is scaled to
  // roughly [-1, 1].
  void render(float* out, float* aux, int numFrames);

  // True once the engine has produced sound since the last reset. Used by the
  // voice manager to decide whether a voice can be skipped.
  bool hasRendered() const { return nextInternalIndex_ > 0; }

  double hostSampleRate() const { return hostSampleRate_; }

 private:
  void renderEngineBlock();
  void ensureInternalSample(int64_t absoluteIndex);
  float internalOut(int64_t absoluteIndex) const;
  float internalAux(int64_t absoluteIndex) const;

  // Band-limited resampling from the engine clock to the host rate.
  void buildResampler();
  void interpolate(int64_t index, float fraction, float* outValue, float* auxValue);
  void interpolateMain(int64_t index, float fraction, float* outValue);

  // Upstream types are held by pointer because their definitions are kept out
  // of this header. The allocator is declared first so that the voice (which
  // borrows its scratch memory) is destroyed first.
  std::unique_ptr<stmlib::BufferAllocator> allocator_;
  std::unique_ptr<plaits::Voice> voice_;
  std::unique_ptr<plaits::Patch> patch_;
  std::unique_ptr<plaits::Modulations> modulations_;
  // The upstream DSP allocates all of its scratch buffers from this block and
  // reuses it between engines (the firmware gives it 16 KB; the extra headroom
  // keeps future engines safe).
  static constexpr size_t kRamBlockSize = 32 * 1024;
  std::vector<uint8_t> ramBlock_;

  // Engine history ring. 4096 samples is ~85 ms at 48 kHz, far more than the
  // two samples of look-ahead the resampler ever needs.
  static constexpr int kRingSize = 4096;  // must be a power of two
  std::vector<float> ringOut_;
  std::vector<float> ringAux_;
  int64_t nextInternalIndex_ = 0;

  double hostSampleRate_ = kEngineSampleRate;
  double sourcePosition_ = 0.0;  // absolute position in engine samples
  double sourceIncrement_ = 1.0;

  // Kaiser-windowed sinc kernel, stored per fractional phase. Rebuilt only in
  // prepare() (never on the audio thread once running).
  static constexpr int kResamplerTaps = 24;    // even: symmetric around the point
  static constexpr int kResamplerPhases = 256; // fractional resolution
  std::vector<float> kernel_;                  // (phases + 1) * taps

  int model_ = 0;
  GateMode gateMode_ = GateMode::Enveloped;
  bool gateOpen_ = false;

  float pitch_ = 60.0f;
  float harmonics_ = 0.5f;
  float timbre_ = 0.5f;
  float morph_ = 0.5f;
  float decay_ = 0.5f;
  float lpgColour_ = 0.5f;
};

}  // namespace acna
