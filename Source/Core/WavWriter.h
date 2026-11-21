#pragma once

#include <cstdint>
#include <fstream>
#include <string>

namespace acna {

// Minimal WAV writer used by the offline renderers, tests and (later) the
// capture/export subsystem. Intentionally dependency free so that the DSP
// layer can bounce audio without pulling in JUCE.
class WavWriter {
 public:
  enum class Format {
    Int16,
    Float32,
  };

  WavWriter() = default;
  ~WavWriter();

  WavWriter(const WavWriter&) = delete;
  WavWriter& operator=(const WavWriter&) = delete;

  bool open(const std::string& path,
            int sampleRate,
            int numChannels,
            Format format = Format::Float32);

  // Interleaved samples, `numFrames` frames of `numChannels` channels.
  void write(const float* interleaved, int numFrames);

  void close();

  // Patches the RIFF/data sizes without closing the file. Used by continuous
  // capture so an interrupted session still has a valid WAV on disk.
  void refreshHeader();

  bool isOpen() const { return file_.is_open(); }
  int framesWritten() const { return framesWritten_; }

 private:
  void writeHeader();

  std::ofstream file_;
  std::string path_;
  int sampleRate_ = 48000;
  int numChannels_ = 2;
  Format format_ = Format::Float32;
  int framesWritten_ = 0;
  bool headerWritten_ = false;
};

}  // namespace acna
