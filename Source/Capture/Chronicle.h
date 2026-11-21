#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace acna {

// ---------------------------------------------------------------------------
// ACNA CHRONICLE
//
// Persistent capture and musical memory (M4). Runs a background writer so the
// audio thread only ever copies into a lock-free ring.
//
//   * Rolling buffer: a fixed-size, disk-backed circular file holding the last
//     N seconds of the master output (30 s .. 30 min).
//   * Moment capture: writes the last N seconds of that buffer to a WAV plus a
//     sidecar of metadata and the complete plugin state.
//   * Continuous recording: streams to disk, periodically refreshing the WAV
//     header so an interrupted session can be recovered on the next launch.
//   * Branches: a moment flagged as a development branch; loading it restores
//     the captured state without touching the living session.
//
// Everything is JUCE-free so that capture can be exercised headlessly.
// ---------------------------------------------------------------------------

struct CaptureInfo {
  std::string name;
  std::string wavPath;
  std::string statePath;
  std::string kind;  // moment | branch | continuous | auto | recovered
  double seconds = 0.0;
  int bar = 0;
  uint32_t seed = 0;
  int64_t createdUnix = 0;
};

class Chronicle {
 public:
  Chronicle();
  ~Chronicle();

  Chronicle(const Chronicle&) = delete;
  Chronicle& operator=(const Chronicle&) = delete;

  // ---- lifecycle (control thread) --------------------------------------
  void setDirectory(const std::string& directory);
  const std::string& directory() const;

  // Opens the rolling file and starts the writer thread. Safe to call again
  // when the sample rate changes; restarts the buffer.
  bool prepare(double sampleRate, int channels, double windowSeconds);
  void shutdown();

  // ---- audio thread -----------------------------------------------------
  void pushBlock(const float* interleaved, int frames);

  // ---- capture requests (control thread) --------------------------------
  // `state` is the serialised plugin state stored next to the audio so the
  // moment can be restored or developed later.
  void requestCapture(double seconds, const std::vector<uint8_t>& state,
                      const std::string& name, const std::string& kind, int bar,
                      uint32_t seed);
  bool startContinuous(const std::vector<uint8_t>& state, int bar, uint32_t seed);
  void stopContinuous();
  bool continuousActive() const;

  // ---- settings ---------------------------------------------------------
  void setWindowSeconds(double seconds);
  double windowSeconds() const;
  double bufferedSeconds() const;
  void setAutoCapture(bool enabled);
  bool autoCapture() const;

  // ---- queries (control thread) ----------------------------------------
  std::vector<CaptureInfo> captures() const;
  bool loadState(const CaptureInfo& info, std::vector<uint8_t>& state) const;
  void refresh();

  uint32_t captureCount() const;
  int droppedBlocks() const;
  std::string lastError() const;
  double sampleRate() const;

  // Finalises any interrupted `.part.wav` recordings found in the directory.
  int recoverInterrupted();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace acna
