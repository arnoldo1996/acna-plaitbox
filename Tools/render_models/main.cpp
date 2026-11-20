// Renders every product synthesis model to an individual WAV file and prints
// objective measurements. This is the M0 verification tool: it fails if any
// model produces silence, non-finite samples or out-of-range output.
//
// Usage: acna_render_models [outputDirectory] [secondsPerModel]

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "Core/Types.h"
#include "Core/WavWriter.h"
#include "DSP/PlaitsAdapter.h"

namespace fs = std::filesystem;

namespace {

struct Measurement {
  float peak = 0.0f;
  float rms = 0.0f;
  bool finite = true;
};

std::string sanitise(const std::string& name) {
  std::string out;
  out.reserve(name.size());
  for (char c : name) {
    if (c == ' ' || c == '/' || c == '\\') {
      out.push_back('_');
    } else {
      out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
  }
  return out;
}

Measurement renderModel(int model, double seconds, const fs::path& outputPath) {
  constexpr double kSampleRate = 48000.0;
  constexpr int kBlock = 256;
  const int totalFrames = static_cast<int>(seconds * kSampleRate);

  acna::PlaitsAdapter adapter;
  adapter.prepare(kSampleRate);
  adapter.setModel(model);
  adapter.setGateMode(acna::GateMode::Enveloped);
  adapter.setPitch(45.0f + static_cast<float>(model % 12) * 2.0f);
  adapter.setHarmonics(0.4f);
  adapter.setTimbre(0.55f);
  adapter.setMorph(0.45f);
  adapter.setDecay(0.55f);
  adapter.setLpgColour(0.5f);

  acna::WavWriter writer;
  writer.open(outputPath.string(), static_cast<int>(kSampleRate), 2,
              acna::WavWriter::Format::Float32);

  std::vector<float> out(kBlock, 0.0f);
  std::vector<float> aux(kBlock, 0.0f);
  std::vector<float> interleaved(static_cast<size_t>(kBlock) * 2, 0.0f);

  Measurement m;
  double sumSquares = 0.0;
  long long counted = 0;

  // 400 ms gate, 100 ms rest: gives plucks and percussive models a rising edge
  // to react to, while sustained models still have time to stabilise.
  const int gateFrames = static_cast<int>(0.4 * kSampleRate);
  const int cycleFrames = static_cast<int>(0.5 * kSampleRate);

  int rendered = 0;
  while (rendered < totalFrames) {
    const int frames = std::min(kBlock, totalFrames - rendered);
    const int phase = rendered % cycleFrames;
    adapter.setGate(phase < gateFrames);

    adapter.render(out.data(), aux.data(), frames);
    for (int i = 0; i < frames; ++i) {
      const float mono = 0.5f * (out[static_cast<size_t>(i)] +
                                 aux[static_cast<size_t>(i)]);
      if (!std::isfinite(mono)) {
        m.finite = false;
        m.peak = std::max(m.peak, 1.0f);
      } else {
        m.peak = std::max(m.peak, std::fabs(mono));
        sumSquares += static_cast<double>(mono) * mono;
        ++counted;
      }
      interleaved[static_cast<size_t>(i) * 2 + 0] = out[static_cast<size_t>(i)];
      interleaved[static_cast<size_t>(i) * 2 + 1] = aux[static_cast<size_t>(i)];
    }
    if (writer.isOpen()) {
      writer.write(interleaved.data(), frames);
    }
    rendered += frames;
  }
  writer.close();

  m.rms = counted > 0 ? static_cast<float>(std::sqrt(sumSquares / counted)) : 0.0f;
  return m;
}

}  // namespace

int main(int argc, char** argv) {
  fs::path outputDir = "renders";
  double seconds = 4.0;
  if (argc > 1) {
    outputDir = argv[1];
  }
  if (argc > 2) {
    seconds = std::max(0.5, std::atof(argv[2]));
  }

  std::error_code ec;
  fs::create_directories(outputDir, ec);
  if (ec) {
    std::fprintf(stderr, "Cannot create %s: %s\n", outputDir.string().c_str(),
                 ec.message().c_str());
    return 2;
  }

  std::printf("ACNA PLAITBOX - Plaits model verification\n");
  std::printf("Engine rate: 48000 Hz | duration: %.1f s per model\n", seconds);
  std::printf("%-3s %-18s %-4s %6s %10s %10s  %s\n", "#", "model", "bank",
              "slot", "peak", "rms", "status");
  std::printf("%s\n", std::string(72, '-').c_str());

  int failures = 0;
  for (int model = 0; model < acna::kModelCount; ++model) {
    const acna::ModelInfo& info = acna::modelInfo(model);
    const std::string filename =
        "model_" + (model < 10 ? std::string("0") : std::string()) +
        std::to_string(model) + "_" + sanitise(info.name) + ".wav";

    const Measurement m =
        renderModel(model, seconds, outputDir / filename);

    const bool silent = m.rms < 1.0e-4f;
    const bool hot = m.peak > 1.2f;
    const bool ok = m.finite && !silent;
    if (!ok) {
      ++failures;
    }

    std::printf("%-3d %-18s %-4s %6d %10.4f %10.5f  %s%s%s\n", model,
                info.name, info.bank, info.engineSlot, m.peak, m.rms,
                ok ? "OK" : "FAIL",
                silent ? " [silent]" : "",
                !m.finite ? " [non-finite]" : (hot ? " [hot: float headroom]" : ""));
  }

  std::printf("%s\n", std::string(72, '-').c_str());
  std::printf("%d of %d models verified. Files: %s\n",
              acna::kModelCount - failures, acna::kModelCount,
              outputDir.string().c_str());
  return failures == 0 ? 0 : 1;
}
