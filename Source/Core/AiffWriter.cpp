#include "Core/AiffWriter.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace acna {
namespace {

void putU16(std::ofstream& out, uint16_t value) {
  out.put(static_cast<char>((value >> 8) & 0xff));
  out.put(static_cast<char>(value & 0xff));
}

void putU32(std::ofstream& out, uint32_t value) {
  out.put(static_cast<char>((value >> 24) & 0xff));
  out.put(static_cast<char>((value >> 16) & 0xff));
  out.put(static_cast<char>((value >> 8) & 0xff));
  out.put(static_cast<char>(value & 0xff));
}

void patchU32(std::ofstream& out, std::streampos pos, uint32_t value) {
  const std::streampos current = out.tellp();
  out.seekp(pos);
  putU32(out, value);
  out.seekp(current);
}

// 80-bit IEEE 754 extended precision, as used by AIFF sample rates.
void putExtended(std::ofstream& out, double value) {
  if (value <= 0.0) {
    for (int i = 0; i < 10; ++i) {
      out.put(0);
    }
    return;
  }
  int exponent = 0;
  const double mantissa = std::frexp(value, &exponent);  // [0.5, 1)
  const uint16_t biased = static_cast<uint16_t>(exponent - 1 + 16383);
  uint64_t bits = static_cast<uint64_t>(std::ldexp(mantissa, 64));
  out.put(static_cast<char>((biased >> 8) & 0xff));
  out.put(static_cast<char>(biased & 0xff));
  for (int i = 7; i >= 0; --i) {
    out.put(static_cast<char>((bits >> (i * 8)) & 0xff));
  }
}

}  // namespace

AiffWriter::~AiffWriter() { close(); }

bool AiffWriter::open(const std::string& path, int sampleRate, int numChannels) {
  close();
  sampleRate_ = sampleRate;
  numChannels_ = std::max(1, numChannels);
  framesWritten_ = 0;

  file_.open(path, std::ios::binary | std::ios::trunc);
  if (!file_.is_open()) {
    return false;
  }
  writeHeader();
  return true;
}

void AiffWriter::writeHeader() {
  const uint32_t dataBytes = 0;  // patched on close
  const uint32_t formSize = 4 + 26 + 8 + 8 + dataBytes;

  file_.write("FORM", 4);
  putU32(file_, formSize);
  file_.write("AIFF", 4);

  file_.write("COMM", 4);
  putU32(file_, 18);
  putU16(file_, static_cast<uint16_t>(numChannels_));
  putU32(file_, 0);  // frame count, patched on close
  putU16(file_, 16);  // bits per sample
  putExtended(file_, static_cast<double>(sampleRate_));

  file_.write("SSND", 4);
  putU32(file_, 8 + dataBytes);
  putU32(file_, 0);  // offset
  putU32(file_, 0);  // block size

  headerWritten_ = true;
}

void AiffWriter::write(const float* interleaved, int numFrames) {
  if (!file_.is_open() || interleaved == nullptr || numFrames <= 0) {
    return;
  }
  const int samples = numFrames * numChannels_;
  std::vector<uint8_t> pcm(static_cast<size_t>(samples) * 2);
  for (int i = 0; i < samples; ++i) {
    const float clamped = std::max(-1.0f, std::min(1.0f, interleaved[i]));
    const int16_t value = static_cast<int16_t>(std::lround(clamped * 32767.0f));
    pcm[static_cast<size_t>(i) * 2] = static_cast<uint8_t>((value >> 8) & 0xff);
    pcm[static_cast<size_t>(i) * 2 + 1] = static_cast<uint8_t>(value & 0xff);
  }
  file_.write(reinterpret_cast<const char*>(pcm.data()),
              static_cast<std::streamsize>(pcm.size()));
  framesWritten_ += numFrames;
}

void AiffWriter::close() {
  if (!file_.is_open()) {
    return;
  }
  if (headerWritten_) {
    const uint32_t dataBytes = static_cast<uint32_t>(framesWritten_) *
                               static_cast<uint32_t>(numChannels_) * 2u;
    patchU32(file_, 4, 4u + 26u + 8u + 8u + dataBytes);   // FORM size
    patchU32(file_, 22, static_cast<uint32_t>(framesWritten_));  // COMM frames
    patchU32(file_, 42, 8u + dataBytes);                  // SSND size
  }
  file_.flush();
  file_.close();
  headerWritten_ = false;
}

}  // namespace acna
