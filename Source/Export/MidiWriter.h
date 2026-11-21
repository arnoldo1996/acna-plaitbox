#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace acna {

// Minimal Standard MIDI File writer (format 1, one track per voice).
struct MidiNote {
  int voice = 0;
  int note = 60;
  float velocity = 0.8f;
  double startBeats = 0.0;
  double durationBeats = 1.0;
};

bool writeMidiFile(const std::string& path, const std::vector<MidiNote>& notes,
                   double bpm, int ticksPerQuarter = 960);

}  // namespace acna
