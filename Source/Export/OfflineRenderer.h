#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Core/Types.h"
#include "Generation/Musical.h"

namespace acna {

// Offline composition render (M5). Renders a deterministic piece from the
// current session settings, then writes a master, per-voice stems, MIDI, a loop
// and optional seed variations, plus a manifest and session snapshot.
enum class ExportFileFormat { WavFloat32, WavInt16, AiffInt16 };

struct ArrangementSceneSetting {
  int section = 1;
  int bars = 8;
};

struct ExportSettings {
  int bars = 32;
  double bpm = 120.0;
  double sampleRate = 48000.0;
  double masterGainDb = -6.0;

  bool stems = true;
  bool midi = true;
  bool loops = true;
  ExportFileFormat format = ExportFileFormat::WavFloat32;
  int loopBars = 8;
  int variations = 1;

  std::vector<VoiceConfig> voices;
  MusicalIntent intent;
  double arcMinutes = 60.0;
  float structure = 0.5f;
  float memory = 0.25f;
  uint32_t seed = 0;
  std::vector<uint8_t> pluginState;  // optional snapshot copied to PROJECT/

  // M6: optional manual arrangement; overrides the autonomous section walk.
  std::vector<ArrangementSceneSetting> scenes;
  bool arrangementEnabled = false;
  bool arrangementLoop = true;
};

struct SectionSpan {
  std::string name;
  int startBar = 0;
  int bars = 0;
};

struct ExportResult {
  bool ok = false;
  bool cancelled = false;
  std::string folder;
  std::string error;
  double seconds = 0.0;
  float peak = 0.0f;
  int midiNotes = 0;
  std::vector<SectionSpan> sections;
};

class OfflineRenderer {
 public:
  // Renders into `<parentDirectory>/PLAITBOX_<timestamp>`. `progress` receives
  // 0..1; `cancelled` is polled between blocks.
  ExportResult render(const ExportSettings& settings,
                      const std::string& parentDirectory,
                      std::function<void(float)> progress = {},
                      std::function<bool()> cancelled = {});

 private:
  ExportResult renderPass(const ExportSettings& settings, const std::string& folder,
                          const std::string& masterFile, bool withStems,
                          bool withMidi, bool withLoop, uint32_t seed,
                          std::function<void(float)> progress,
                          std::function<bool()> cancelled);
};

}  // namespace acna
