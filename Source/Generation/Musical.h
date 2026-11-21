#pragma once

#include <cstdint>
#include <vector>

namespace acna {

// ---------------------------------------------------------------------------
// Scales
// ---------------------------------------------------------------------------

enum class ScaleId {
  Major,
  NaturalMinor,
  Dorian,
  Phrygian,
  Lydian,
  Mixolydian,
  HarmonicMinor,
  PentatonicMinor,
  PentatonicMajor,
  WholeTone,
};

const char* scaleName(ScaleId scale);
int scaleSize(ScaleId scale);
int scaleDegree(ScaleId scale, int degree);

// Snaps a MIDI note to the nearest member of the scale, staying within +/-6
// semitones of the original pitch.
int quantizeToScale(int midiNote, int rootNote, ScaleId scale);

// ---------------------------------------------------------------------------
// Musical intent: the environment the generator works inside (FR-03 level 1)
// ---------------------------------------------------------------------------

struct MusicalIntent {
  int rootNote = 45;  // MIDI note of degree 0 (A2)
  ScaleId scale = ScaleId::PentatonicMinor;

  float density = 0.55f;      // 0..1 event frequency
  float energy = 0.55f;       // 0..1 velocity and register
  float complexity = 0.45f;   // 0..1 subdivision, leaps, ornaments
  float stability = 0.6f;     // 0..1 preservation of existing motifs
  float evolution = 0.4f;     // 0..1 mutation rate per bar
  float swing = 0.12f;        // 0..0.6, delays off-beat steps
  float harmonicDrift = 0.3f; // 0..1 how often the harmonic root moves

  int stepsPerBeat = 4;       // 16th notes by default
  int patternBars = 2;        // musical length of a pattern
};

// ---------------------------------------------------------------------------
// Euclidean rhythm
// ---------------------------------------------------------------------------

// True when step `index` of `steps` is a pulse in the Euclidean distribution of
// `pulses` onsets (Bjorklund). `rotation` shifts the pattern.
bool euclideanStep(int pulses, int steps, int index, int rotation = 0);

// Convenience: build the whole mask.
std::vector<bool> euclideanPattern(int pulses, int steps, int rotation = 0);

// ---------------------------------------------------------------------------
// Deterministic RNG (xorshift32). Each voice owns one so that patterns evolve
// independently but reproducibly from a session seed.
// ---------------------------------------------------------------------------

class Rng {
 public:
  explicit Rng(uint32_t seed = 0x9e3779b9u) : state_(seed == 0 ? 0x9e3779b9u : seed) {}

  uint32_t next() {
    uint32_t x = state_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state_ = x;
    return x;
  }

  float uniform() { return static_cast<float>(next() >> 8) / 16777216.0f; }
  int range(int lo, int hi) {
    if (hi <= lo) {
      return lo;
    }
    return lo + static_cast<int>(next() % static_cast<uint32_t>(hi - lo + 1));
  }
  bool chance(float probability) { return uniform() < probability; }

  uint32_t state() const { return state_; }
  void seed(uint32_t s) { state_ = s == 0 ? 0x9e3779b9u : s; }

 private:
  uint32_t state_;
};

}  // namespace acna
