#include "Core/WavWriter.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace acna {
namespace {

void putU32(std::ofstream& f, uint32_t v) {
  char b[4] = {static_cast<char>(v & 0xff),
               static_cast<char>((v >> 8) & 0xff),
               static_cast<char>((v >> 16) & 0xff),
               static_cast<char>((v >> 24) & 0xff)};
  f.write(b, 4);
}

void putU16(std::ofstream& f, uint16_t v) {
  char b[2] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff)};
  f.write(b, 2);
}

void patchU32(std::ofstream& f, std::streampos pos, uint32_t v) {
  const std::streampos current = f.tellp();
  f.seekp(pos);
  putU32(f, v);
  f.seekp(current);
}

}  // namespace

WavWriter::~WavWriter() {
  close();
}

bool WavWriter::open(const std::string& path,
                     int sampleRate,
                     int numChannels,
                     Format format) {
  close();

  path_ = path;
  sampleRate_ = sampleRate;
  numChannels_ = numChannels;
  format_ = format;
  framesWritten_ = 0;

  file_.open(path, std::ios::binary | std::ios::trunc);
  if (!file_.is_open()) {
    return false;
  }
  writeHeader();
  return true;
}

void WavWriter::writeHeader() {
  const bool isFloat = format_ == Format::Float32;
  const uint16_t bytesPerSample = isFloat ? 4 : 2;
  const uint16_t blockAlign =
      static_cast<uint16_t>(numChannels_ * bytesPerSample);

  file_.write("RIFF", 4);
  putU32(file_, 0);  // patched on close
  file_.write("WAVE", 4);

  file_.write("fmt ", 4);
  putU32(file_, isFloat ? 18u : 16u);
  putU16(file_, isFloat ? 3u : 1u);  // 3 = IEEE float, 1 = PCM
  putU16(file_, static_cast<uint16_t>(numChannels_));
  putU32(file_, static_cast<uint32_t>(sampleRate_));
  putU32(file_, static_cast<uint32_t>(sampleRate_) * blockAlign);
  putU16(file_, blockAlign);
  putU16(file_, static_cast<uint16_t>(bytesPerSample * 8));
  if (isFloat) {
    putU16(file_, 0);  // cbSize
  }

  file_.write("data", 4);
  putU32(file_, 0);  // patched on close

  headerWritten_ = true;
}

void WavWriter::write(const float* interleaved, int numFrames) {
  if (!file_.is_open() || interleaved == nullptr || numFrames <= 0) {
    return;
  }

  const int numSamples = numFrames * numChannels_;
  if (format_ == Format::Float32) {
    file_.write(reinterpret_cast<const char*>(interleaved),
                static_cast<std::streamsize>(numSamples) *
                    static_cast<std::streamsize>(sizeof(float)));
  } else {
    std::vector<int16_t> pcm(static_cast<size_t>(numSamples));
    for (int i = 0; i < numSamples; ++i) {
      const float clamped = std::max(-1.0f, std::min(1.0f, interleaved[i]));
      pcm[static_cast<size_t>(i)] =
          static_cast<int16_t>(std::lround(clamped * 32767.0f));
    }
    file_.write(reinterpret_cast<const char*>(pcm.data()),
                static_cast<std::streamsize>(numSamples) *
                    static_cast<std::streamsize>(sizeof(int16_t)));
  }
  framesWritten_ += numFrames;
}

void WavWriter::close() {
  if (!file_.is_open()) {
    return;
  }

  if (headerWritten_) {
    const bool isFloat = format_ == Format::Float32;
    const uint16_t bytesPerSample = isFloat ? 4 : 2;
    const uint32_t dataBytes = static_cast<uint32_t>(framesWritten_) *
                               static_cast<uint32_t>(numChannels_) *
                               bytesPerSample;
    // RIFF size = file size - 8. The header is 44 bytes for PCM and 46 for
    // IEEE float (18-byte fmt chunk).
    const uint32_t headerBytes = isFloat ? 46u : 44u;
    patchU32(file_, 4, headerBytes - 8u + dataBytes);
    patchU32(file_, headerBytes - 4u, dataBytes);
  }

  file_.flush();
  file_.close();
  headerWritten_ = false;
}

}  // namespace acna
