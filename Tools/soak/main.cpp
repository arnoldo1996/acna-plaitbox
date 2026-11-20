// Long-duration stability soak test.
//
// Renders continuous audio while a "control thread" keeps triggering notes,
// changing parameters, switching models and muting voices — the same mix of
// operations a live session performs. It watches for non-finite output,
// runaway levels and unbounded memory growth.
//
// Usage: acna_soak [--seconds N] [--rate HZ] [--block N] [--quiet]
//
// The default is one hour of audio. At ~17x realtime that is a few minutes of
// wall clock; a full 24-hour acceptance run is a single overnight invocation.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "Core/Types.h"
#include "DSP/VoiceManager.h"

#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__)
#include <fstream>
#include <unistd.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#endif

namespace {

size_t currentRssBytes() {
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS counters{};
  if (GetProcessMemoryInfo(GetCurrentProcess(), &counters,
                           sizeof(counters)) != 0) {
    return static_cast<size_t>(counters.WorkingSetSize);
  }
  return 0;
#elif defined(__linux__)
  std::ifstream status("/proc/self/statm");
  size_t pages = 0;
  size_t resident = 0;
  if (status >> pages >> resident) {
    return resident * static_cast<size_t>(sysconf(_SC_PAGESIZE));
  }
  return 0;
#elif defined(__APPLE__)
  mach_task_basic_info info{};
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
    return static_cast<size_t>(info.resident_size);
  }
  return 0;
#else
  return 0;
#endif
}

struct Rng {
  uint32_t state = 0x12345678u;
  uint32_t next() {
    state = state * 1664525u + 1013904223u;
    return state;
  }
  float uniform() { return static_cast<float>(next() >> 8) / 16777216.0f; }
  int range(int lo, int hi) {
    return lo + static_cast<int>(uniform() * static_cast<float>(hi - lo + 1));
  }
};

}  // namespace

int main(int argc, char** argv) {
  double seconds = 3600.0;
  double sampleRate = 48000.0;
  int block = 256;
  bool quiet = false;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--seconds" && i + 1 < argc) {
      seconds = std::max(1.0, std::atof(argv[++i]));
    } else if (arg == "--rate" && i + 1 < argc) {
      sampleRate = std::atof(argv[++i]);
    } else if (arg == "--block" && i + 1 < argc) {
      block = std::max(16, std::atoi(argv[++i]));
    } else if (arg == "--quiet") {
      quiet = true;
    } else {
      std::fprintf(stderr, "Unknown argument: %s\n", arg.c_str());
      return 2;
    }
  }

  acna::VoiceManager manager;
  manager.prepare(sampleRate);

  Rng rng;
  for (int i = 0; i < manager.numVoices(); ++i) {
    acna::VoiceConfig config = manager.voice(i).config();
    config.model = i % acna::kModelCount;
    config.pitch = 40.0f + static_cast<float>(i);
    config.gateMode = acna::GateMode::Enveloped;
    config.pan = -0.8f + 1.6f * (static_cast<float>(i) / 15.0f);
    manager.voice(i).setConfig(config);
  }

  const int totalFrames = static_cast<int>(seconds * sampleRate);
  const int logEveryFrames = static_cast<int>(60.0 * sampleRate);
  std::vector<float> buffer(static_cast<size_t>(block) * 2, 0.0f);

  float globalPeak = 0.0f;
  bool finite = true;
  int rendered = 0;
  int nextLog = logEveryFrames;
  int eventCountdown = 0;
  int parameterCountdown = 0;
  uint32_t droppedEvents = 0;

  const size_t rssAtStart = currentRssBytes();
  size_t rssWarm = 0;
  const auto wallStart = std::chrono::steady_clock::now();

  if (!quiet) {
    std::printf("ACNA PLAITBOX soak test\n");
    std::printf("Duration: %.0f s of audio at %.0f Hz, %d-frame blocks\n",
                seconds, sampleRate, block);
    std::printf("%10s %10s %8s %8s %10s\n", "audio(s)", "wall(s)", "active",
                "peak", "rss(MB)");
  }

  while (rendered < totalFrames) {
    const int frames = std::min(block, totalFrames - rendered);

    // --- control-thread activity -----------------------------------------
    eventCountdown -= frames;
    if (eventCountdown <= 0) {
      eventCountdown = static_cast<int>(0.01 * sampleRate);  // 100 Hz event rate
      const int voice = rng.range(0, manager.numVoices() - 1);
      const float note = 40.0f + static_cast<float>(rng.range(0, 36));
      const float duration = 0.05f + 0.5f * rng.uniform();
      if (!manager.voice(voice).noteOn(note, 0.4f + 0.6f * rng.uniform(),
                                       duration)) {
        ++droppedEvents;
      }
    }

    parameterCountdown -= frames;
    if (parameterCountdown <= 0) {
      parameterCountdown = static_cast<int>(0.25 * sampleRate);
      const int voice = rng.range(0, manager.numVoices() - 1);
      acna::VoiceConfig config = manager.voice(voice).config();
      config.harmonics = rng.uniform();
      config.timbre = rng.uniform();
      config.morph = rng.uniform();
      config.decay = 0.2f + 0.7f * rng.uniform();
      if (rng.uniform() < 0.15f) {
        config.model = rng.range(0, acna::kModelCount - 1);
      }
      manager.voice(voice).setConfig(config);

      if (rng.uniform() < 0.05f) {
        manager.setMute(voice, !manager.isAudible(voice));
      }
    }

    // --- audio-thread work -----------------------------------------------
    manager.render(buffer.data(), frames, 2);

    for (int i = 0; i < frames * 2; ++i) {
      const float v = buffer[static_cast<size_t>(i)];
      if (!std::isfinite(v)) {
        finite = false;
      } else {
        globalPeak = std::max(globalPeak, std::fabs(v));
      }
    }

    rendered += frames;

    if (rendered >= nextLog) {
      nextLog += logEveryFrames;
      const double wall = std::chrono::duration<double>(
                              std::chrono::steady_clock::now() - wallStart)
                              .count();
      const size_t rss = currentRssBytes();
      if (rssWarm == 0 && rendered > static_cast<int>(5.0 * sampleRate)) {
        rssWarm = rss;
      }
      if (!quiet) {
        std::printf("%10.0f %10.1f %8d %8.3f %10.1f\n", rendered / sampleRate,
                    wall, manager.activeVoiceCount(), manager.peak(),
                    rss / (1024.0 * 1024.0));
      }
    }
  }

  const size_t rssAtEnd = currentRssBytes();
  const double wall = std::chrono::duration<double>(
                          std::chrono::steady_clock::now() - wallStart)
                          .count();
  const double audioSeconds = static_cast<double>(rendered) / sampleRate;
  const double growthMb =
      (static_cast<double>(rssAtEnd) - static_cast<double>(rssWarm)) /
      (1024.0 * 1024.0);

  std::printf("\n--- summary ---\n");
  std::printf("Audio rendered   : %.1f s (%.1fx realtime)\n", audioSeconds,
              audioSeconds / std::max(1.0e-9, wall));
  std::printf("Peak output      : %.4f\n", globalPeak);
  std::printf("Dropped events   : %u\n", droppedEvents);
  std::printf("RSS start/warm/end: %.1f / %.1f / %.1f MB\n",
              rssAtStart / (1024.0 * 1024.0), rssWarm / (1024.0 * 1024.0),
              rssAtEnd / (1024.0 * 1024.0));
  std::printf("Memory growth after warm-up: %.2f MB\n", growthMb);

  bool ok = finite && globalPeak < 8.0f;
  if (rssWarm != 0 && growthMb > 64.0) {
    ok = false;
    std::printf("FAIL: memory grew more than 64 MB after warm-up\n");
  }
  if (!finite) {
    std::printf("FAIL: non-finite samples detected\n");
  }
  if (globalPeak >= 8.0f) {
    std::printf("FAIL: runaway output level\n");
  }
  std::printf("Result: %s\n", ok ? "PASS" : "FAIL");
  return ok ? 0 : 1;
}
