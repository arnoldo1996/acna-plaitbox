#include "Generation/Musical.h"

#include <algorithm>
#include <array>

namespace acna {
namespace {

struct ScaleDef {
  const char* name;
  std::vector<int> degrees;
};

const std::array<ScaleDef, 10> kScales = {{
    {"Major", {0, 2, 4, 5, 7, 9, 11}},
    {"Natural Minor", {0, 2, 3, 5, 7, 8, 10}},
    {"Dorian", {0, 2, 3, 5, 7, 9, 10}},
    {"Phrygian", {0, 1, 3, 5, 7, 8, 10}},
    {"Lydian", {0, 2, 4, 6, 7, 9, 11}},
    {"Mixolydian", {0, 2, 4, 5, 7, 9, 10}},
    {"Harmonic Minor", {0, 2, 3, 5, 7, 8, 11}},
    {"Pentatonic Minor", {0, 3, 5, 7, 10}},
    {"Pentatonic Major", {0, 2, 4, 7, 9}},
    {"Whole Tone", {0, 2, 4, 6, 8, 10}},
}};

const ScaleDef& def(ScaleId scale) {
  const int index = std::max(0, std::min(9, static_cast<int>(scale)));
  return kScales[static_cast<size_t>(index)];
}

}  // namespace

const char* scaleName(ScaleId scale) { return def(scale).name; }

int scaleSize(ScaleId scale) { return static_cast<int>(def(scale).degrees.size()); }

int scaleDegree(ScaleId scale, int degree) {
  const auto& degrees = def(scale).degrees;
  const int size = static_cast<int>(degrees.size());
  int octave = 0;
  int index = degree;
  if (index < 0) {
    octave = (index - size + 1) / size;
    index -= octave * size;
  } else {
    octave = index / size;
    index %= size;
  }
  return degrees[static_cast<size_t>(index)] + 12 * octave;
}

int quantizeToScale(int midiNote, int rootNote, ScaleId scale) {
  const int relative = midiNote - rootNote;
  int best = relative;
  int bestDistance = 1000;
  // Search a couple of octaves either side; the search is cheap and keeps the
  // function correct for wide source ranges.
  for (int octave = -2; octave <= 2; ++octave) {
    for (int degree = 0; degree < scaleSize(scale); ++degree) {
      const int candidate = scaleDegree(scale, degree) + 12 * octave;
      const int distance = std::abs(candidate - relative);
      if (distance < bestDistance) {
        bestDistance = distance;
        best = candidate;
      }
    }
  }
  return rootNote + best;
}

bool euclideanStep(int pulses, int steps, int index, int rotation) {
  if (steps <= 0) {
    return false;
  }
  pulses = std::max(0, std::min(steps, pulses));
  if (pulses == 0) {
    return false;
  }
  if (pulses == steps) {
    return true;
  }

  int i = (index - rotation) % steps;
  if (i < 0) {
    i += steps;
  }

  // Bresenham/Bjorklund distribution, then rotated so the first onset lands on
  // the downbeat. E(4,16) = x...x...x...x..., E(5,8) = x.xx.xx.
  auto rawHit = [&](int sIndex) {
    int bucket = 0;
    for (int s = 0; s <= sIndex; ++s) {
      bucket += pulses;
      const bool wrapped = bucket >= steps;
      if (wrapped) {
        bucket -= steps;
      }
      if (s == sIndex) {
        return wrapped;
      }
    }
    return false;
  };

  int firstOnset = -1;
  for (int s = 0; s < steps; ++s) {
    if (rawHit(s)) {
      firstOnset = s;
      break;
    }
  }
  if (firstOnset < 0) {
    return false;
  }

  return rawHit((i + firstOnset) % steps);
}

std::vector<bool> euclideanPattern(int pulses, int steps, int rotation) {
  std::vector<bool> mask(static_cast<size_t>(std::max(0, steps)), false);
  for (int i = 0; i < steps; ++i) {
    mask[static_cast<size_t>(i)] = euclideanStep(pulses, steps, i, rotation);
  }
  return mask;
}

}  // namespace acna
