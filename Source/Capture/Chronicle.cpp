#include "Capture/Chronicle.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#include "Core/WavWriter.h"

namespace fs = std::filesystem;

namespace acna {
namespace {

constexpr size_t kRingSeconds = 4;      // audio-thread slack before drops
constexpr size_t kCopyChunkFrames = 4096;
constexpr int kWorkerSleepMs = 4;
constexpr double kAutoCooldownSeconds = 25.0;

int64_t nowUnix() {
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string timestampForFile() {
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

std::string timestampForName() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buffer[16];
  std::strftime(buffer, sizeof(buffer), "%H:%M:%S", &tm);
  return std::string(buffer);
}

std::string sanitise(const std::string& name) {
  std::string out;
  out.reserve(name.size());
  for (char c : name) {
    out.push_back((c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
                   c == '"' || c == '<' || c == '>' || c == '|')
                      ? '_'
                      : c);
  }
  return out;
}

}  // namespace

struct Chronicle::Impl {
  struct Request {
    double seconds = 30.0;
    std::vector<uint8_t> state;
    std::string name;
    std::string kind = "moment";
    int bar = 0;
    uint32_t seed = 0;
  };

  // ---- configuration ---------------------------------------------------
  std::string directory;
  std::atomic<double> windowSeconds{60.0};
  std::atomic<bool> autoCapture{false};
  double sampleRate = 48000.0;
  int channels = 2;
  std::atomic<double> sampleRateOut{48000.0};

  // ---- audio-thread ring ----------------------------------------------
  std::vector<float> ring;
  size_t ringCapacity = 0;  // interleaved samples
  std::atomic<size_t> ringWrite{0};
  std::atomic<size_t> ringRead{0};
  std::atomic<int> droppedBlocks{0};

  // ---- worker ----------------------------------------------------------
  std::thread worker;
  std::atomic<bool> running{false};
  std::atomic<bool> prepared{false};

  // ---- rolling buffer --------------------------------------------------
  mutable std::mutex rollingMutex;
  std::fstream rolling;
  size_t capacityFrames = 0;
  size_t writeFrame = 0;
  size_t filledFrames = 0;

  // ---- continuous recording -------------------------------------------
  std::mutex continuousMutex;
  std::unique_ptr<WavWriter> continuousWriter;
  std::string continuousPartPath;
  std::vector<uint8_t> continuousState;
  int continuousBar = 0;
  uint32_t continuousSeed = 0;
  std::atomic<bool> continuousActive{false};
  double continuousSeconds = 0.0;
  int64_t lastHeaderMs = 0;

  // ---- requests --------------------------------------------------------
  std::mutex requestMutex;
  std::deque<Request> requests;

  // ---- telemetry -------------------------------------------------------
  std::atomic<uint32_t> captures{0};
  mutable std::mutex errorMutex;
  std::string error;

  // ---- auto detection --------------------------------------------------
  float rmsSlow = 0.0f;
  float rmsFast = 0.0f;
  double sinceAutoSeconds = 1000.0;
  double sinceEvalSeconds = 0.0;

  void setError(const std::string& message) {
    std::lock_guard<std::mutex> lock(errorMutex);
    error = message;
  }

  std::string getError() const {
    std::lock_guard<std::mutex> lock(errorMutex);
    return error;
  }

  // ---------------------------------------------------------------------
  bool openRolling() {
    std::lock_guard<std::mutex> lock(rollingMutex);
    if (rolling.is_open()) {
      rolling.close();
    }
    std::error_code ec;
    fs::create_directories(directory, ec);

    capacityFrames = static_cast<size_t>(
        std::max(5.0, std::min(3600.0, windowSeconds.load())) * sampleRate);
    writeFrame = 0;
    filledFrames = 0;

    const fs::path path = fs::path(directory) / "rolling.raw";
    rolling.open(path, std::ios::in | std::ios::out | std::ios::binary |
                           std::ios::trunc);
    if (!rolling.is_open()) {
      setError("cannot open rolling buffer");
      return false;
    }

    // Preallocate so the capture path never has to grow the file.
    const std::streamoff bytes = static_cast<std::streamoff>(
        capacityFrames * static_cast<size_t>(channels) * sizeof(float));
    rolling.seekp(bytes - 1);
    rolling.put(0);
    rolling.seekp(0);
    rolling.flush();
    return true;
  }

  void writeRolling(const float* data, size_t frames) {
    std::lock_guard<std::mutex> lock(rollingMutex);
    if (!rolling.is_open() || capacityFrames == 0) {
      return;
    }
    size_t done = 0;
    while (done < frames) {
      const size_t chunk =
          std::min(frames - done, capacityFrames - writeFrame);
      const std::streamoff offset = static_cast<std::streamoff>(
          writeFrame * static_cast<size_t>(channels) * sizeof(float));
      rolling.seekp(offset);
      rolling.write(
          reinterpret_cast<const char*>(data + done * static_cast<size_t>(channels)),
          static_cast<std::streamsize>(chunk * static_cast<size_t>(channels) *
                                       sizeof(float)));
      done += chunk;
      writeFrame = (writeFrame + chunk) % capacityFrames;
      filledFrames = std::min(capacityFrames, filledFrames + chunk);
    }
  }

  bool readRollingLast(double seconds, WavWriter& writer, size_t* framesRead) {
    std::lock_guard<std::mutex> lock(rollingMutex);
    const size_t wanted = static_cast<size_t>(
        std::max(0.0, seconds) * sampleRate);
    const size_t available = std::min(filledFrames, wanted);
    *framesRead = available;
    if (available == 0 || !rolling.is_open()) {
      return false;
    }

    const size_t start =
        (writeFrame + capacityFrames - available) % capacityFrames;
    std::vector<float> chunk(kCopyChunkFrames * static_cast<size_t>(channels));
    size_t read = 0;
    size_t cursor = start;
    while (read < available) {
      const size_t n =
          std::min(available - read, std::min(kCopyChunkFrames,
                                              capacityFrames - cursor));
      const std::streamoff offset = static_cast<std::streamoff>(
          cursor * static_cast<size_t>(channels) * sizeof(float));
      rolling.seekg(offset);
      rolling.read(reinterpret_cast<char*>(chunk.data()),
                   static_cast<std::streamsize>(n * static_cast<size_t>(channels) *
                                                sizeof(float)));
      if (!rolling.good() && !rolling.eof()) {
        return false;
      }
      writer.write(chunk.data(), static_cast<int>(n));
      read += n;
      cursor = (cursor + n) % capacityFrames;
    }
    return true;
  }

  // ---------------------------------------------------------------------
  void writeMeta(const fs::path& wav, const std::string& name,
                 const std::string& kind, double seconds, int bar,
                 uint32_t seed, const fs::path& state, int64_t created) {
    fs::path meta = wav;
    meta.replace_extension(".meta");
    std::ofstream out(meta, std::ios::trunc);
    if (!out.is_open()) {
      setError("cannot write metadata");
      return;
    }
    out << "name=" << name << "\n";
    out << "kind=" << kind << "\n";
    out << "seconds=" << seconds << "\n";
    out << "bar=" << bar << "\n";
    out << "seed=" << seed << "\n";
    out << "created=" << created << "\n";
    out << "wav=" << wav.filename().string() << "\n";
    if (!state.empty()) {
      out << "state=" << state.filename().string() << "\n";
    }
  }

  fs::path uniquePath(const std::string& kind) const {
    const fs::path base = fs::path(directory) /
                          (kind + "_" + timestampForFile());
    fs::path candidate = base;
    candidate += ".wav";
    int suffix = 1;
    while (fs::exists(candidate)) {
      candidate = base;
      candidate += "_" + std::to_string(suffix++) + ".wav";
    }
    return candidate;
  }

  void performCapture(const Request& request) {
    WavWriter writer;
    const fs::path wav = uniquePath(request.kind.empty() ? "moment" : request.kind);
    if (!writer.open(wav.string(), static_cast<int>(sampleRate), channels,
                     WavWriter::Format::Float32)) {
      setError("cannot create capture file");
      return;
    }

    size_t frames = 0;
    const bool ok = readRollingLast(request.seconds, writer, &frames);
    writer.close();
    if (!ok || frames == 0) {
      std::error_code ec;
      fs::remove(wav, ec);
      setError("not enough audio buffered");
      return;
    }

    fs::path statePath;
    if (!request.state.empty()) {
      statePath = wav;
      statePath.replace_extension(".state");
      std::ofstream out(statePath, std::ios::binary | std::ios::trunc);
      if (out.is_open()) {
        out.write(reinterpret_cast<const char*>(request.state.data()),
                  static_cast<std::streamsize>(request.state.size()));
      } else {
        statePath.clear();
      }
    }

    writeMeta(wav, request.name, request.kind, frames / sampleRate, request.bar,
              request.seed, statePath, nowUnix());
    captures.fetch_add(1);
  }

  // ---------------------------------------------------------------------
  void finaliseContinuous(bool interrupted) {
    std::lock_guard<std::mutex> lock(continuousMutex);
    if (!continuousWriter) {
      return;
    }
    const double seconds =
        static_cast<double>(continuousWriter->framesWritten()) / sampleRate;
    continuousWriter->close();
    continuousWriter.reset();

    fs::path part(continuousPartPath);
    fs::path final = part;
    std::string name = final.stem().string();
    if (name.size() > 5 && name.substr(name.size() - 5) == ".part") {
      name = name.substr(0, name.size() - 5);
    }
    final = part.parent_path() / (name + ".wav");

    std::error_code ec;
    fs::rename(part, final, ec);
    if (ec) {
      setError("cannot finalise continuous capture");
      continuousActive.store(false);
      return;
    }

    fs::path statePath;
    if (!continuousState.empty()) {
      statePath = final;
      statePath.replace_extension(".state");
      std::ofstream out(statePath, std::ios::binary | std::ios::trunc);
      if (out.is_open()) {
        out.write(reinterpret_cast<const char*>(continuousState.data()),
                  static_cast<std::streamsize>(continuousState.size()));
      }
    }

    writeMeta(final, interrupted ? "Recovered recording" : "Continuous recording",
              interrupted ? "recovered" : "continuous", seconds, continuousBar,
              continuousSeed, statePath, nowUnix());
    continuousActive.store(false);
    continuousState.clear();
  }

  // ---------------------------------------------------------------------
  void handleRequest(const Request& request) {
    performCapture(request);
  }

  void evaluateAutoCapture(float rms) {
    if (!autoCapture.load() || !prepared.load()) {
      return;
    }
    rmsFast = rmsFast * 0.6f + rms * 0.4f;
    rmsSlow = rmsSlow * 0.995f + rms * 0.005f;

    if (sinceAutoSeconds < kAutoCooldownSeconds) {
      return;
    }
    if (rmsFast > std::max(0.02f, rmsSlow * 2.2f)) {
      Request request;
      request.seconds = 30.0;
      request.name = "Energy surge " + timestampForName();
      request.kind = "auto";
      request.bar = 0;
      request.seed = 0;
      handleRequest(request);
      sinceAutoSeconds = 0.0;
    }
  }

  void workerLoop() {
    std::vector<float> scratch(kCopyChunkFrames * static_cast<size_t>(channels) *
                               2);
    size_t lastHeaderCheck = 0;

    while (running.load(std::memory_order_acquire)) {
      // ---- drain the ring ---------------------------------------------
      size_t read = ringRead.load(std::memory_order_relaxed);
      const size_t write = ringWrite.load(std::memory_order_acquire);
      size_t available = write - read;

      while (available > 0) {
        const size_t maxFrames = scratch.size() / static_cast<size_t>(channels);
        size_t frames = std::min(available / static_cast<size_t>(channels),
                                 maxFrames);
        if (frames == 0) {
          break;
        }

        // Copy out of the wrapping ring.
        size_t copied = 0;
        while (copied < frames) {
          const size_t pos = (read + copied * static_cast<size_t>(channels)) %
                             ringCapacity;
          const size_t contiguous = std::min(
              frames - copied,
              (ringCapacity - pos) / static_cast<size_t>(channels));
          std::memcpy(scratch.data() + copied * static_cast<size_t>(channels),
                      ring.data() + pos,
                      contiguous * static_cast<size_t>(channels) * sizeof(float));
          copied += contiguous;
        }

        writeRolling(scratch.data(), frames);

        {
          std::lock_guard<std::mutex> clock(continuousMutex);
          if (continuousWriter && continuousActive.load()) {
            continuousWriter->write(scratch.data(), static_cast<int>(frames));
            continuousSeconds += static_cast<double>(frames) / sampleRate;

            const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now().time_since_epoch())
                                 .count();
            if (now - lastHeaderCheck > 4000) {
              continuousWriter->refreshHeader();
              lastHeaderCheck = now;
            }
          }
        }

        // Auto-detection on the first channel.
        float sum = 0.0f;
        for (size_t i = 0; i < frames; ++i) {
          const float v = scratch[i * static_cast<size_t>(channels)];
          sum += v * v;
        }
        if (frames > 0) {
          evaluateAutoCapture(std::sqrt(sum / static_cast<float>(frames)));
        }

        read += frames * static_cast<size_t>(channels);
        available -= frames * static_cast<size_t>(channels);
        ringRead.store(read, std::memory_order_release);
      }

      // ---- requests ----------------------------------------------------
      std::deque<Request> pending;
      {
        std::lock_guard<std::mutex> lock(requestMutex);
        pending.swap(requests);
      }
      for (const auto& request : pending) {
        handleRequest(request);
      }

      sinceAutoSeconds += 0.004;
      std::this_thread::sleep_for(std::chrono::milliseconds(kWorkerSleepMs));
    }
  }

  // ---------------------------------------------------------------------
  std::vector<CaptureInfo> scan() const {
    std::vector<CaptureInfo> result;
    std::error_code ec;
    if (!fs::exists(directory, ec)) {
      return result;
    }
    for (const auto& entry : fs::directory_iterator(directory, ec)) {
      if (!entry.is_regular_file() || entry.path().extension() != ".meta") {
        continue;
      }
      std::ifstream in(entry.path());
      if (!in.is_open()) {
        continue;
      }
      CaptureInfo info;
      std::string line;
      std::string stateFile;
      while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
          continue;
        }
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        if (key == "name") {
          info.name = value;
        } else if (key == "kind") {
          info.kind = value;
        } else if (key == "seconds") {
          info.seconds = std::atof(value.c_str());
        } else if (key == "bar") {
          info.bar = std::atoi(value.c_str());
        } else if (key == "seed") {
          info.seed = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
        } else if (key == "created") {
          info.createdUnix = std::atoll(value.c_str());
        } else if (key == "state") {
          stateFile = value;
        }
      }
      if (info.name.empty()) {
        info.name = entry.path().stem().string();
      }
      info.wavPath = (entry.path().parent_path() / (entry.path().stem().string() + ".wav"))
                         .string();
      if (!stateFile.empty()) {
        info.statePath =
            (entry.path().parent_path() / stateFile).string();
      }
      result.push_back(std::move(info));
    }

    std::sort(result.begin(), result.end(),
              [](const CaptureInfo& a, const CaptureInfo& b) {
                return a.createdUnix > b.createdUnix;
              });
    return result;
  }
};

// ===========================================================================

Chronicle::Chronicle() : impl_(std::make_unique<Impl>()) {
  impl_->directory = (fs::current_path() / "captures").string();
}

Chronicle::~Chronicle() { shutdown(); }

void Chronicle::setDirectory(const std::string& directory) {
  impl_->directory = directory;
  std::error_code ec;
  fs::create_directories(impl_->directory, ec);
}

const std::string& Chronicle::directory() const { return impl_->directory; }

bool Chronicle::prepare(double sampleRate, int channels, double windowSeconds) {
  shutdown();

  impl_->sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
  impl_->channels = std::max(1, channels);
  impl_->sampleRateOut.store(impl_->sampleRate);
  impl_->windowSeconds.store(windowSeconds);

  const size_t ringSamples = static_cast<size_t>(impl_->sampleRate * kRingSeconds) *
                             static_cast<size_t>(impl_->channels);
  impl_->ring.assign(ringSamples, 0.0f);
  impl_->ringCapacity = ringSamples;
  impl_->ringWrite.store(0);
  impl_->ringRead.store(0);
  impl_->droppedBlocks.store(0);

  if (!impl_->openRolling()) {
    return false;
  }
  impl_->running.store(true, std::memory_order_release);
  impl_->worker = std::thread([this] { impl_->workerLoop(); });
  impl_->prepared.store(true);
  recoverInterrupted();
  return true;
}

void Chronicle::shutdown() {
  if (impl_->running.exchange(false, std::memory_order_acq_rel)) {
    if (impl_->worker.joinable()) {
      impl_->worker.join();
    }
  }
  impl_->finaliseContinuous(false);
  if (impl_->rolling.is_open()) {
    impl_->rolling.close();
  }
  impl_->prepared.store(false);
}

void Chronicle::pushBlock(const float* interleaved, int frames) {
  if (!impl_->prepared.load(std::memory_order_relaxed) || interleaved == nullptr ||
      frames <= 0) {
    return;
  }

  const size_t samples = static_cast<size_t>(frames) *
                         static_cast<size_t>(impl_->channels);
  const size_t write = impl_->ringWrite.load(std::memory_order_relaxed);
  const size_t read = impl_->ringRead.load(std::memory_order_acquire);
  if (impl_->ringCapacity - (write - read) < samples) {
    impl_->droppedBlocks.fetch_add(1, std::memory_order_relaxed);
    return;
  }

  size_t copied = 0;
  while (copied < samples) {
    const size_t pos = (write + copied) % impl_->ringCapacity;
    const size_t contiguous = std::min(samples - copied, impl_->ringCapacity - pos);
    std::memcpy(impl_->ring.data() + pos, interleaved + copied,
                contiguous * sizeof(float));
    copied += contiguous;
  }
  impl_->ringWrite.store(write + samples, std::memory_order_release);
}

void Chronicle::requestCapture(double seconds, const std::vector<uint8_t>& state,
                               const std::string& name, const std::string& kind,
                               int bar, uint32_t seed) {
  Impl::Request request;
  request.seconds = seconds;
  request.state = state;
  request.name = name.empty() ? ("Moment " + timestampForName()) : name;
  request.kind = kind.empty() ? "moment" : kind;
  request.bar = bar;
  request.seed = seed;
  {
    std::lock_guard<std::mutex> lock(impl_->requestMutex);
    impl_->requests.push_back(std::move(request));
  }
}

bool Chronicle::startContinuous(const std::vector<uint8_t>& state, int bar,
                                uint32_t seed) {
  std::lock_guard<std::mutex> lock(impl_->continuousMutex);
  if (impl_->continuousWriter) {
    return true;
  }
  const fs::path part =
      fs::path(impl_->directory) / ("continuous_" + timestampForFile() + ".part.wav");
  auto writer = std::make_unique<WavWriter>();
  if (!writer->open(part.string(), static_cast<int>(impl_->sampleRate), impl_->channels,
                    WavWriter::Format::Float32)) {
    impl_->setError("cannot start continuous capture");
    return false;
  }
  impl_->continuousWriter = std::move(writer);
  impl_->continuousPartPath = part.string();
  impl_->continuousState = state;
  impl_->continuousBar = bar;
  impl_->continuousSeed = seed;
  impl_->lastHeaderMs = 0;
  impl_->continuousActive.store(true);
  return true;
}

void Chronicle::stopContinuous() {
  impl_->finaliseContinuous(false);
}

bool Chronicle::continuousActive() const { return impl_->continuousActive.load(); }

void Chronicle::setWindowSeconds(double seconds) {
  const double clamped = std::max(5.0, std::min(3600.0, seconds));
  if (std::abs(clamped - impl_->windowSeconds.load()) < 0.5) {
    return;
  }
  impl_->windowSeconds.store(clamped);
  if (impl_->prepared.load()) {
    impl_->openRolling();
  }
}

double Chronicle::windowSeconds() const { return impl_->windowSeconds.load(); }

double Chronicle::bufferedSeconds() const {
  std::lock_guard<std::mutex> lock(impl_->rollingMutex);
  return static_cast<double>(impl_->filledFrames) / impl_->sampleRate;
}

void Chronicle::setAutoCapture(bool enabled) { impl_->autoCapture.store(enabled); }
bool Chronicle::autoCapture() const { return impl_->autoCapture.load(); }

std::vector<CaptureInfo> Chronicle::captures() const { return impl_->scan(); }

bool Chronicle::loadState(const CaptureInfo& info, std::vector<uint8_t>& state) const {
  if (info.statePath.empty()) {
    return false;
  }
  std::ifstream in(info.statePath, std::ios::binary | std::ios::ate);
  if (!in.is_open()) {
    return false;
  }
  const std::streamsize size = in.tellg();
  if (size <= 0) {
    return false;
  }
  in.seekg(0);
  state.resize(static_cast<size_t>(size));
  in.read(reinterpret_cast<char*>(state.data()), size);
  return in.good();
}

void Chronicle::refresh() {
  // Scans happen on demand; this exists for symmetry with future indexing.
}

uint32_t Chronicle::captureCount() const { return impl_->captures.load(); }
int Chronicle::droppedBlocks() const { return impl_->droppedBlocks.load(); }
std::string Chronicle::lastError() const { return impl_->getError(); }
double Chronicle::sampleRate() const { return impl_->sampleRateOut.load(); }

int Chronicle::recoverInterrupted() {
  int recovered = 0;
  std::error_code ec;
  if (!fs::exists(impl_->directory, ec)) {
    return 0;
  }

  for (const auto& entry : fs::directory_iterator(impl_->directory, ec)) {
    if (!entry.is_regular_file()) {
      continue;
    }
    const std::string name = entry.path().filename().string();
    if (name.size() < 10 ||
        name.substr(name.size() - 9) != ".part.wav") {
      continue;
    }
    if (!impl_->continuousPartPath.empty() &&
        entry.path().string() == impl_->continuousPartPath) {
      continue;  // currently recording
    }

    // Patch the WAV sizes from the file length, then finalise the name.
    const auto size = fs::file_size(entry.path(), ec);
    if (ec || size < 46) {
      continue;
    }
    const uint32_t dataBytes = static_cast<uint32_t>(size - 46);
    {
      std::fstream file(entry.path(), std::ios::in | std::ios::out | std::ios::binary);
      if (!file.is_open()) {
        continue;
      }
      const uint32_t riffBytes = 38 + dataBytes;
      file.seekp(4);
      file.write(reinterpret_cast<const char*>(&riffBytes), 4);
      file.seekp(42);
      file.write(reinterpret_cast<const char*>(&dataBytes), 4);
    }

    fs::path final = entry.path();
    std::string base = final.filename().string();
    if (base.size() > 10 && base.substr(base.size() - 9) == ".part.wav") {
      base = base.substr(0, base.size() - 9) + ".wav";
    }
    final = final.parent_path() / base;
    fs::rename(entry.path(), final, ec);
    if (ec) {
      continue;
    }

    const double seconds =
        static_cast<double>(dataBytes) /
        (static_cast<double>(impl_->channels) * sizeof(float) * impl_->sampleRate);
    impl_->writeMeta(final, "Recovered recording", "recovered", seconds, 0, 0,
                     fs::path(), nowUnix());
    ++recovered;
  }

  return recovered;
}

}  // namespace acna
