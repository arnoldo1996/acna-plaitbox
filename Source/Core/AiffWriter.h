#pragma once

#include <cstdint>
#include <fstream>
#include <string>

namespace acna {

// Minimal AIFF (16-bit PCM) writer, mirroring the WavWriter API. AIFC/float is
// not implemented; float exports use WAV.
class AiffWriter {
 public:
  AiffWriter() = default;
  ~AiffWriter();

  AiffWriter(const AiffWriter&) = delete;
  AiffWriter& operator=(const AiffWriter&) = delete;

  bool open(const std::string& path, int sampleRate, int numChannels);
  void write(const float* interleaved, int numFrames);
  void close();

  bool isOpen() const { return file_.is_open(); }
  int framesWritten() const { return framesWritten_; }

 private:
  void writeHeader();

  std::ofstream file_;
  int sampleRate_ = 48000;
  int numChannels_ = 2;
  int framesWritten_ = 0;
  bool headerWritten_ = false;
};

}  // namespace acna
