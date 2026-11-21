#include "Export/MidiWriter.h"

#include <algorithm>
#include <cmath>
#include <fstream>

namespace acna {
namespace {

void writeU16(std::ofstream& out, uint16_t value) {
  out.put(static_cast<char>((value >> 8) & 0xff));
  out.put(static_cast<char>(value & 0xff));
}

void writeU32(std::ofstream& out, uint32_t value) {
  out.put(static_cast<char>((value >> 24) & 0xff));
  out.put(static_cast<char>((value >> 16) & 0xff));
  out.put(static_cast<char>((value >> 8) & 0xff));
  out.put(static_cast<char>(value & 0xff));
}

void writeVarLen(std::ofstream& out, uint32_t value) {
  unsigned char buffer[5];
  int count = 0;
  buffer[count++] = static_cast<unsigned char>(value & 0x7f);
  while ((value >>= 7) > 0) {
    buffer[count++] = static_cast<unsigned char>((value & 0x7f) | 0x80);
  }
  for (int i = count - 1; i >= 0; --i) {
    out.put(static_cast<char>(buffer[i]));
  }
}

struct Event {
  uint32_t tick = 0;
  int order = 0;  // note-offs before note-ons at the same tick
  uint8_t status = 0;
  uint8_t data1 = 0;
  uint8_t data2 = 0;
};

}  // namespace

bool writeMidiFile(const std::string& path, const std::vector<MidiNote>& notes,
                   double bpm, int ticksPerQuarter) {
  if (ticksPerQuarter <= 0) {
    ticksPerQuarter = 960;
  }

  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    return false;
  }

  const uint16_t ppq = static_cast<uint16_t>(ticksPerQuarter);

  // Header: format 1, 16 tracks (one per voice).
  out.write("MThd", 4);
  writeU32(out, 6);
  writeU16(out, 1);
  writeU16(out, 16);
  writeU16(out, ppq);

  for (int voice = 0; voice < 16; ++voice) {
    std::vector<Event> events;
    for (const auto& note : notes) {
      if (note.voice != voice) {
        continue;
      }
      const uint8_t channel = static_cast<uint8_t>(voice & 0x0f);
      const uint8_t pitch = static_cast<uint8_t>(
          std::max(0, std::min(127, note.note)));
      const uint8_t velocity = static_cast<uint8_t>(
          std::max(1, std::min(127, static_cast<int>(std::lround(note.velocity * 127.0f)))));

      const uint32_t start = static_cast<uint32_t>(
          std::llround(std::max(0.0, note.startBeats) * ppq));
      const uint32_t length = static_cast<uint32_t>(
          std::llround(std::max(0.05, note.durationBeats) * ppq));

      Event on;
      on.tick = start;
      on.order = 1;
      on.status = static_cast<uint8_t>(0x90 | channel);
      on.data1 = pitch;
      on.data2 = velocity;
      events.push_back(on);

      Event off;
      off.tick = start + length;
      off.order = 0;
      off.status = static_cast<uint8_t>(0x80 | channel);
      off.data1 = pitch;
      off.data2 = 0;
      events.push_back(off);
    }

    std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
      if (a.tick != b.tick) {
        return a.tick < b.tick;
      }
      return a.order < b.order;
    });

    // Track chunk.
    std::ofstream& track = out;
    std::streampos lengthPos;
    out.write("MTrk", 4);
    lengthPos = out.tellp();
    writeU32(out, 0);  // patched below

    // Tempo meta on the first track only (microseconds per quarter note).
    if (voice == 0) {
      const uint32_t microseconds =
          static_cast<uint32_t>(std::llround(60000000.0 / std::max(20.0, bpm)));
      writeVarLen(track, 0);
      track.put(static_cast<char>(0xff));
      track.put(static_cast<char>(0x51));
      track.put(static_cast<char>(0x03));
      track.put(static_cast<char>((microseconds >> 16) & 0xff));
      track.put(static_cast<char>((microseconds >> 8) & 0xff));
      track.put(static_cast<char>(microseconds & 0xff));
    }

    // Track name.
    const std::string name = "ACNA Voice " + std::to_string(voice + 1);
    writeVarLen(track, 0);
    track.put(static_cast<char>(0xff));
    track.put(static_cast<char>(0x03));
    writeVarLen(track, static_cast<uint32_t>(name.size()));
    track.write(name.data(), static_cast<std::streamsize>(name.size()));

    uint32_t previousTick = 0;
    for (const auto& event : events) {
      writeVarLen(track, event.tick - previousTick);
      previousTick = event.tick;
      track.put(static_cast<char>(event.status));
      track.put(static_cast<char>(event.data1));
      track.put(static_cast<char>(event.data2));
    }

    // End of track.
    writeVarLen(track, 0);
    track.put(static_cast<char>(0xff));
    track.put(static_cast<char>(0x2f));
    track.put(static_cast<char>(0x00));

    const std::streampos endPos = out.tellp();
    const uint32_t trackBytes =
        static_cast<uint32_t>(endPos - lengthPos - std::streamoff(4));
    out.seekp(lengthPos);
    writeU32(out, trackBytes);
    out.seekp(endPos);
  }

  out.flush();
  return out.good();
}

}  // namespace acna
