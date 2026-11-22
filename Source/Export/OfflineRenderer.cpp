#include "Export/OfflineRenderer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>

#include "Core/AiffWriter.h"
#include "Core/WavWriter.h"
#include "DSP/VoiceManager.h"
#include "Export/MidiWriter.h"
#include "Generation/GenerativeEngine.h"
#include "stmlib/utils/random.h"

namespace fs = std::filesystem;

namespace acna {
namespace {

constexpr int kBlock = 256;

// Writes the same samples through either the WAV or AIFF writer.
class OutputWriter {
 public:
  bool open(const std::string& path, int sampleRate, int channels,
            ExportFileFormat format) {
    if (format == ExportFileFormat::AiffInt16) {
      aiff = std::make_unique<AiffWriter>();
      return aiff->open(path, sampleRate, channels);
    }
    wav = std::make_unique<WavWriter>();
    return wav->open(path, sampleRate, channels,
                     format == ExportFileFormat::WavFloat32
                         ? WavWriter::Format::Float32
                         : WavWriter::Format::Int16);
  }
  void write(const float* data, int frames) {
    if (wav) {
      wav->write(data, frames);
    } else if (aiff) {
      aiff->write(data, frames);
    }
  }
  void close() {
    if (wav) wav->close();
    if (aiff) aiff->close();
  }

 private:
  std::unique_ptr<WavWriter> wav;
  std::unique_ptr<AiffWriter> aiff;
};
constexpr int kTailBars = 2;

float panGain(float pan, bool right) {
  const float angle = (pan + 1.0f) * 0.25f * 3.14159265358979f;
  return right ? std::sin(angle) : std::cos(angle);
}

std::string timestamp() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buffer[32];
  std::strftime(buffer, sizeof(buffer), "%Y%m%d_%H%M%S", &tm);
  return std::string(buffer);
}

std::string jsonEscape(const std::string& value) {
  std::string out;
  for (char c : value) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
    }
    out.push_back(c);
  }
  return out;
}

std::string fileExtension(ExportFileFormat format) {
  return format == ExportFileFormat::AiffInt16 ? ".aiff" : ".wav";
}

std::string voiceFileName(int voice, ExportFileFormat format) {
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "voice_%02d", voice + 1);
  return std::string(buffer) + fileExtension(format);
}

}  // namespace

ExportResult OfflineRenderer::render(const ExportSettings& settings,
                                     const std::string& parentDirectory,
                                     std::function<void(float)> progress,
                                     std::function<bool()> cancelled) {
  ExportResult result;

  std::error_code ec;
  fs::create_directories(parentDirectory, ec);

  fs::path folder = fs::path(parentDirectory) / ("PLAITBOX_" + timestamp());
  int suffix = 1;
  while (fs::exists(folder, ec)) {
    folder = fs::path(parentDirectory) /
             ("PLAITBOX_" + timestamp() + "_" + std::to_string(suffix++));
  }
  fs::create_directories(folder / "MASTER", ec);
  fs::create_directories(folder / "VARIATIONS", ec);

  ExportResult main = renderPass(
      settings, folder.string(),
      "MASTER/composition" + fileExtension(settings.format), settings.stems,
      settings.midi, settings.loops, settings.seed,
      [&](float p) {
        if (progress) {
          progress(p * 0.8f);
        }
      },
      cancelled);

  if (!main.ok) {
    result.ok = false;
    result.cancelled = main.cancelled;
    result.error = main.error;
    result.folder = folder.string();
    return result;
  }

  result = main;
  result.folder = folder.string();

  // ---- seed variations ---------------------------------------------------
  const int variations = std::max(1, std::min(8, settings.variations));
  for (int v = 2; v <= variations; ++v) {
    if (cancelled && cancelled()) {
      result.cancelled = true;
      break;
    }
    char name[32];
    std::snprintf(name, sizeof(name), "VARIATIONS/var_%02d.wav", v);
    const uint32_t variationSeed =
        settings.seed * 1664525u + 1013904223u + static_cast<uint32_t>(v) * 7919u;
    const float base = 0.8f + 0.2f * static_cast<float>(v - 2) /
                                  static_cast<float>(std::max(1, variations - 1));
    ExportResult pass = renderPass(
        settings, folder.string(), name, false, false, false, variationSeed,
        [&](float p) {
          if (progress) {
            progress(base + p * (1.0f - base) * 0.9f);
          }
        },
        cancelled);
    if (!pass.ok) {
      break;
    }
  }

  // ---- session snapshot --------------------------------------------------
  if (!settings.pluginState.empty()) {
    fs::create_directories(folder / "PROJECT", ec);
    std::ofstream state(folder / "PROJECT" / "session.state", std::ios::binary);
    if (state.is_open()) {
      state.write(reinterpret_cast<const char*>(settings.pluginState.data()),
                  static_cast<std::streamsize>(settings.pluginState.size()));
    }
  }

  // ---- manifest ----------------------------------------------------------
  {
    std::ofstream manifest(folder / "manifest.json");
    if (manifest.is_open()) {
      manifest << "{\n";
      manifest << "  \"product\": \"ACNA PLAITBOX\",\n";
      manifest << "  \"bars\": " << settings.bars << ",\n";
      manifest << "  \"bpm\": " << settings.bpm << ",\n";
      manifest << "  \"seed\": " << settings.seed << ",\n";
      manifest << "  \"sampleRate\": " << settings.sampleRate << ",\n";
      manifest << "  \"masterGainDb\": " << settings.masterGainDb << ",\n";
      manifest << "  \"peak\": " << result.peak << ",\n";
      manifest << "  \"seconds\": " << result.seconds << ",\n";
      manifest << "  \"variations\": " << variations << ",\n";
      manifest << "  \"midiNotes\": " << result.midiNotes << ",\n";
      manifest << "  \"sections\": [\n";
      for (size_t i = 0; i < result.sections.size(); ++i) {
        manifest << "    {\"name\": \"" << jsonEscape(result.sections[i].name)
                 << "\", \"startBar\": " << result.sections[i].startBar
                 << ", \"bars\": " << result.sections[i].bars << "}";
        manifest << (i + 1 < result.sections.size() ? ",\n" : "\n");
      }
      manifest << "  ]\n}\n";
    }
  }

  std::ofstream readme(folder / "README.txt");
  if (readme.is_open()) {
    readme << "ACNA PLAITBOX export\n";
    readme << "====================\n\n";
    readme << "MASTER/composition.wav   full mix\n";
    if (settings.stems) {
      readme << "STEMS/voice_XX.wav       per-voice stems (post level/pan)\n";
    }
    if (settings.midi) {
      readme << "MIDI/composition.mid     generated notes, one track per voice\n";
    }
    if (settings.loops) {
      readme << "LOOPS/loop_" << settings.loopBars << "bars.wav   loop excerpt\n";
    }
    if (variations > 1) {
      readme << "VARIATIONS/var_XX.wav    same settings, different seeds\n";
    }
    if (!settings.pluginState.empty()) {
      readme << "PROJECT/session.state    restorable session snapshot\n";
    }
    readme << "manifest.json            settings, sections and measurements\n";
  }

  if (progress) {
    progress(1.0f);
  }
  result.ok = !result.cancelled;
  return result;
}

ExportResult OfflineRenderer::renderPass(const ExportSettings& settings,
                                         const std::string& folder,
                                         const std::string& masterFile,
                                         bool withStems, bool withMidi,
                                         bool withLoop, uint32_t seed,
                                         std::function<void(float)> progress,
                                         std::function<bool()> cancelled) {
  ExportResult result;
  result.folder = folder;

  const double sampleRate = settings.sampleRate > 0.0 ? settings.sampleRate : 48000.0;
  const double bpm = std::max(20.0, settings.bpm);
  const double secondsPerBeat = 60.0 / bpm;
  const int framesPerBar =
      static_cast<int>(std::lround(4.0 * secondsPerBeat * sampleRate));
  const int totalFrames = settings.bars * framesPerBar;
  const int tailFrames = kTailBars * framesPerBar;
  const int renderFrames = totalFrames + tailFrames;
  if (renderFrames <= 0) {
    result.error = "empty render";
    return result;
  }

  std::error_code ec;
  const fs::path masterPath = fs::path(folder) / masterFile;
  fs::create_directories(masterPath.parent_path(), ec);

  VoiceManager voices;
  voices.prepare(sampleRate);
  for (int i = 0; i < kMaxVoices; ++i) {
    if (i < static_cast<int>(settings.voices.size())) {
      voices.voice(i).setConfig(settings.voices[static_cast<size_t>(i)]);
    }
  }

  GenerativeEngine generator;
  generator.prepare(sampleRate);
  generator.setSeed(seed);
  generator.setTempo(bpm);
  generator.setIntent(settings.intent);
  generator.setEvolution(settings.arcMinutes, settings.structure, settings.memory);
  generator.setRunning(true);
  generator.setGenerating(true);

  if (!settings.scenes.empty()) {
    std::vector<GenerativeEngine::Scene> scenes;
    scenes.reserve(settings.scenes.size());
    for (const auto& scene : settings.scenes) {
      GenerativeEngine::Scene converted;
      converted.section = scene.section;
      converted.bars = scene.bars;
      scenes.push_back(converted);
    }
    generator.setArrangement(scenes, settings.arrangementEnabled,
                             settings.arrangementLoop);
  }

  // The Plaits DSP shares one global noise RNG (stmlib::Random). Seed it so an
  // offline render is reproducible within the same build: same settings, same
  // audio.
  stmlib::Random::Seed(seed ^ 0x9e3779b9u);

  std::vector<MidiNote> notes;
  generator.setNoteCallback([&notes](const GenerativeEngine::NoteRecord& record) {
    MidiNote note;
    note.voice = record.voice;
    note.note = record.note;
    note.velocity = record.velocity;
    note.startBeats = record.startBeats;
    note.durationBeats = record.durationBeats;
    notes.push_back(note);
  });

  OutputWriter master;
  if (!master.open(masterPath.string(), static_cast<int>(sampleRate), 2,
                   settings.format)) {
    result.error = "cannot create master file";
    return result;
  }

  std::vector<std::unique_ptr<OutputWriter>> stems;
  if (withStems) {
    const fs::path stemDir = fs::path(folder) / "STEMS";
    fs::create_directories(stemDir, ec);
    stems.resize(kMaxVoices);
    for (int i = 0; i < kMaxVoices; ++i) {
      const auto config = voices.voice(i).config();
      if (!config.enabled) {
        continue;
      }
      auto writer = std::make_unique<OutputWriter>();
      if (!writer->open((stemDir / voiceFileName(i, settings.format)).string(),
                        static_cast<int>(sampleRate), 2, settings.format)) {
        result.error = "cannot create stem file";
        master.close();
        return result;
      }
      stems[static_cast<size_t>(i)] = std::move(writer);
    }
  }

  std::unique_ptr<OutputWriter> loop;
  int loopFramesWritten = 0;
  const int loopFrames = std::max(1, settings.loopBars) * framesPerBar;
  if (withLoop) {
    const fs::path loopDir = fs::path(folder) / "LOOPS";
    fs::create_directories(loopDir, ec);
    loop = std::make_unique<OutputWriter>();
    const std::string name =
        "loop_" + std::to_string(std::max(1, settings.loopBars)) + "bars" +
        fileExtension(settings.format);
    if (!loop->open((loopDir / name).string(), static_cast<int>(sampleRate), 2,
                    settings.format)) {
      loop.reset();
    }
  }

  const float masterGain =
      static_cast<float>(std::pow(10.0, settings.masterGainDb / 20.0));

  std::vector<float> masterBuffer(static_cast<size_t>(kBlock) * 2, 0.0f);
  std::vector<std::vector<float>> stemBuffers(
      kMaxVoices, std::vector<float>(static_cast<size_t>(kBlock) * 2, 0.0f));

  float peak = 0.0f;
  int rendered = 0;
  int lastBar = -1;
  std::vector<SectionSpan> sections;
  bool generatorStopped = false;

  while (rendered < renderFrames) {
    if (cancelled && cancelled()) {
      result.cancelled = true;
      break;
    }
    if (progress && (rendered / kBlock) % 64 == 0) {
      progress(static_cast<float>(rendered) / static_cast<float>(renderFrames));
    }

    if (!generatorStopped && rendered >= totalFrames) {
      generator.setRunning(false);
      generatorStopped = true;
    }

    const int frames = std::min(kBlock, renderFrames - rendered);
    generator.render(voices, frames);

    std::fill(masterBuffer.begin(), masterBuffer.end(), 0.0f);

    for (int v = 0; v < kMaxVoices; ++v) {
      const auto config = voices.voice(v).config();
      if (!config.enabled) {
        continue;
      }
      auto& buffer = stemBuffers[static_cast<size_t>(v)];
      std::fill(buffer.begin(), buffer.end(), 0.0f);
      voices.voice(v).render(buffer.data(), frames, 2,
                             panGain(config.pan, false), panGain(config.pan, true));

      for (int i = 0; i < frames * 2; ++i) {
        masterBuffer[static_cast<size_t>(i)] += buffer[static_cast<size_t>(i)];
      }
      if (!stems.empty() && stems[static_cast<size_t>(v)]) {
        stems[static_cast<size_t>(v)]->write(buffer.data(), frames);
      }
    }

    for (int i = 0; i < frames * 2; ++i) {
      masterBuffer[static_cast<size_t>(i)] *= masterGain;
      peak = std::max(peak, std::fabs(masterBuffer[static_cast<size_t>(i)]));
    }
    master.write(masterBuffer.data(), frames);

    if (loop && loopFramesWritten < loopFrames) {
      const int framesToWrite = std::min(frames, loopFrames - loopFramesWritten);
      loop->write(masterBuffer.data(), framesToWrite);
      loopFramesWritten += framesToWrite;
      if (loopFramesWritten >= loopFrames) {
        loop->close();
        loop.reset();
      }
    }

    const int bar = generator.currentBar();
    if (bar != lastBar) {
      const auto structure = generator.structure();
      if (sections.empty() || sections.back().name != structure.name) {
        if (!sections.empty()) {
          sections.back().bars = bar - sections.back().startBar;
        }
        SectionSpan span;
        span.name = structure.name;
        span.startBar = bar;
        sections.push_back(span);
      }
      lastBar = bar;
    }

    rendered += frames;
  }

  master.close();
  for (auto& stem : stems) {
    if (stem) {
      stem->close();
    }
  }
  if (loop) {
    loop->close();
  }

  if (!sections.empty()) {
    sections.back().bars = std::max(0, settings.bars - sections.back().startBar);
  }

  if (withMidi && !notes.empty()) {
    const fs::path midiDir = fs::path(folder) / "MIDI";
    fs::create_directories(midiDir, ec);
    if (writeMidiFile((midiDir / "composition.mid").string(), notes, bpm)) {
      result.midiNotes = static_cast<int>(notes.size());
    }
  }

  result.peak = peak;
  result.sections = std::move(sections);
  result.seconds = static_cast<double>(rendered) / sampleRate;
  result.ok = !result.cancelled;
  return result;
}

}  // namespace acna
