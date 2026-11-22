#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <mutex>

#include "PluginEditor.h"
#include "Export/ProjectArchive.h"

namespace {
constexpr const char* kMasterGainId = "masterGain";
constexpr const char* kMidiModeId = "midiMode";
constexpr const char* kGenerateId = "generate";
constexpr const char* kTempoId = "tempo";
constexpr const char* kDensityId = "density";
constexpr const char* kEnergyId = "energy";
constexpr const char* kComplexityId = "complexity";
constexpr const char* kStabilityId = "stability";
constexpr const char* kEvolutionId = "evolution";
constexpr const char* kSwingId = "swing";
constexpr const char* kRootId = "root";
constexpr const char* kScaleId = "scale";
constexpr const char* kHarmonicDriftId = "harmonicDrift";
constexpr const char* kVoiceTreeType = "VOICE";
constexpr const char* kVoicesTreeType = "VOICES";
constexpr const char* kRootTreeType = "ACNA_PLAITBOX";
constexpr int kStateVersion = 2;

const acna::VoiceRole kDefaultRoles[acna::kMaxVoices] = {
    acna::VoiceRole::Drone,        acna::VoiceRole::Texture,
    acna::VoiceRole::Bass,         acna::VoiceRole::Bass,
    acna::VoiceRole::Chord,        acna::VoiceRole::Melody,
    acna::VoiceRole::Melody,       acna::VoiceRole::Lead,
    acna::VoiceRole::Texture,      acna::VoiceRole::Percussion,
    acna::VoiceRole::Percussion,   acna::VoiceRole::Percussion,
    acna::VoiceRole::Percussion,   acna::VoiceRole::Percussion,
    acna::VoiceRole::Experimental, acna::VoiceRole::Experimental,
};
}  // namespace

AcnaPlaitboxAudioProcessor::AcnaPlaitboxAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(),
                                                  true)),
      parameters_(*this, nullptr, "ACNA_PARAMETERS", createLayout()) {
  for (auto& channel : noteVoice_) {
    channel.fill(-1);
  }
  for (int i = 0; i < acna::kMaxVoices; ++i) {
    muted_[static_cast<size_t>(i)].store(false);
    enabled_[static_cast<size_t>(i)].store(true);
    soloed_[static_cast<size_t>(i)].store(false);
  }

  randomRng_.seed(static_cast<uint32_t>(juce::Time::getMillisecondCounter()));
  applyDefaultVoiceSetup();

  // Default is modest headroom: a dense 16-voice Plaits ensemble can exceed
  // unity on the float bus, and the limiter is only a safety net.
  if (auto* gain = parameters_.getParameter(kMasterGainId)) {
    gain->setValueNotifyingHost(gain->convertTo0to1(-6.0f));
  }

  limiter_.setThreshold(0.95f);
  limiter_.setRelease(80.0f);

  // Export destination.
  juce::File exportDir =
      juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
          .getChildFile("ACNA PLAITBOX")
          .getChildFile("Exports");
  if (const char* overrideDir = std::getenv("ACNA_EXPORT_DIR")) {
    if (std::strlen(overrideDir) > 0) {
      exportDir = juce::File(juce::String::fromUTF8(overrideDir));
    }
  }
  exportDir.createDirectory();
  exportDirectory_ = exportDir.getFullPathName().toStdString();
}

AcnaPlaitboxAudioProcessor::~AcnaPlaitboxAudioProcessor() {
  exportCancel_.store(true, std::memory_order_relaxed);
  if (exportThread_.joinable()) {
    exportThread_.join();
  }
  chronicle_.shutdown();
}

juce::AudioProcessorValueTreeState::ParameterLayout
AcnaPlaitboxAudioProcessor::createLayout() {
  juce::AudioProcessorValueTreeState::ParameterLayout layout;

  juce::NormalisableRange<float> gainRange(-24.0f, 6.0f, 0.1f);
  gainRange.setSkewForCentre(-6.0f);

  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kMasterGainId, 1}, "Master Gain", gainRange, -6.0f));

  layout.add(std::make_unique<juce::AudioParameterChoice>(
      juce::ParameterID{kMidiModeId, 1}, "MIDI Mode",
      juce::StringArray{"Voice per channel", "Round robin"}, 1));

  // ---- generation ------------------------------------------------------
  layout.add(std::make_unique<juce::AudioParameterBool>(
      juce::ParameterID{kGenerateId, 1}, "Generate", true));

  juce::NormalisableRange<float> tempoRange(40.0f, 220.0f, 0.1f);
  tempoRange.setSkewForCentre(120.0f);
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kTempoId, 1}, "Tempo", tempoRange, 120.0f));

  auto percent = [] {
    juce::NormalisableRange<float> range(0.0f, 100.0f, 0.1f);
    return range;
  };

  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kDensityId, 1}, "Density", percent(), 55.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kEnergyId, 1}, "Energy", percent(), 55.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kComplexityId, 1}, "Complexity", percent(), 45.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kStabilityId, 1}, "Stability", percent(), 60.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kEvolutionId, 1}, "Evolution", percent(), 40.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kSwingId, 1}, "Swing", percent(), 12.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{kHarmonicDriftId, 1}, "Harmonic Drift", percent(), 30.0f));

  layout.add(std::make_unique<juce::AudioParameterChoice>(
      juce::ParameterID{kRootId, 1}, "Root Note",
      juce::StringArray{"A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G",
                        "G#"},
      0));

  juce::StringArray scales;
  for (int i = 0; i < 10; ++i) {
    scales.add(acna::scaleName(static_cast<acna::ScaleId>(i)));
  }
  layout.add(std::make_unique<juce::AudioParameterChoice>(
      juce::ParameterID{kScaleId, 1}, "Scale", scales, 7));  // pentatonic minor

  // ---- long-form evolution (M3) ----------------------------------------
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"arc", 1}, "Arc (minutes)",
      juce::NormalisableRange<float>(5.0f, 240.0f, 1.0f), 60.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"structure", 1}, "Structure", percent(), 50.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"memory", 1}, "Memory", percent(), 25.0f));

  // ---- Chronicle (M4) ---------------------------------------------------
  layout.add(std::make_unique<juce::AudioParameterChoice>(
      juce::ParameterID{"captureWindow", 1}, "Capture Window",
      juce::StringArray{"30 s", "1 min", "5 min", "15 min", "30 min"}, 1));
  layout.add(std::make_unique<juce::AudioParameterChoice>(
      juce::ParameterID{"captureLength", 1}, "Capture Length",
      juce::StringArray{"15 s", "30 s", "1 min", "2 min"}, 1));
  layout.add(std::make_unique<juce::AudioParameterBool>(
      juce::ParameterID{"autoCapture", 1}, "Auto Capture", false));

  return layout;
}

void AcnaPlaitboxAudioProcessor::applyDefaultVoiceSetup() {
  for (int i = 0; i < acna::kMaxVoices; ++i) {
    acna::VoiceConfig config;
    config.id = i;
    config.model = i % acna::kModelCount;
    config.role = kDefaultRoles[i];
    config.gateMode = (i < 2 || i == 8) ? acna::GateMode::Sustained
                                        : acna::GateMode::Enveloped;
    config.pitch = 48.0f + static_cast<float>(i);
    config.harmonics = 0.25f + 0.5f * (static_cast<float>(i % 5) / 4.0f);
    config.timbre = 0.3f + 0.55f * (static_cast<float>(i % 7) / 6.0f);
    config.morph = 0.2f + 0.6f * (static_cast<float>((i * 3) % 7) / 6.0f);
    config.decay = 0.35f + 0.5f * (static_cast<float>(i % 4) / 3.0f);
    config.lpgColour = 0.4f + 0.4f * (static_cast<float>(i % 3) / 2.0f);
    config.level = 0.65f;
    config.pan = -0.8f + 1.6f * (static_cast<float>(i) / 15.0f);
    config.auxSend = 0.15f;
    voiceConfigs_[static_cast<size_t>(i)] = config;
    voiceManager_.voice(i).setConfig(config);
  }
}

void AcnaPlaitboxAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
  currentSampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
  currentBlockSize_ = juce::jmax(64, samplesPerBlock);

  voiceManager_.prepare(currentSampleRate_);
  generator_.prepare(currentSampleRate_);

  // Chronicle: disk-backed rolling buffer in the user's documents folder.
  juce::File captureDir =
      juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
          .getChildFile("ACNA PLAITBOX")
          .getChildFile("Captures");
  if (const char* overrideDir = std::getenv("ACNA_CAPTURE_DIR")) {
    if (std::strlen(overrideDir) > 0) {
      captureDir = juce::File(juce::String::fromUTF8(overrideDir));
    }
  }
  chronicle_.setDirectory(captureDir.getFullPathName().toStdString());
  captureWindowCached_ = captureWindowSeconds();
  capturePrepared_ =
      chronicle_.prepare(currentSampleRate_, 2, captureWindowCached_);
  chronicle_.setAutoCapture([this] {
    if (auto* value = parameters_.getRawParameterValue("autoCapture")) {
      return value->load(std::memory_order_relaxed) > 0.5f;
    }
    return false;
  }());

  captureInterleaved_.assign(8192 * 2, 0.0f);

  // Normal launches start stopped (the transport is under user control).
  // Automated screenshots/tests can opt in to an immediate start.
  if (const char* autoplay = std::getenv("ACNA_AUTOPLAY")) {
    standaloneTransport_.store(autoplay[0] == '1', std::memory_order_relaxed);
  }

  // Allow for hosts that hand us bigger blocks than announced. Bigger blocks
  // are rendered in chunks (see processBlock), so this is a ceiling, not a
  // correctness requirement.
  interleaved_.assign(static_cast<size_t>(juce::jmax(currentBlockSize_, 8192)) * 2, 0.0f);

  masterGain_.reset(currentSampleRate_, 0.02);
  const float gainDb =
      parameters_.getRawParameterValue(kMasterGainId)->load(std::memory_order_relaxed);
  masterGain_.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(gainDb));

  juce::dsp::ProcessSpec spec{currentSampleRate_,
                              static_cast<juce::uint32>(currentBlockSize_), 2};
  limiter_.prepare(spec);
  limiter_.reset();
  loadMeasurer_.reset(currentSampleRate_, currentBlockSize_);
  outputPeak_.store(0.0f, std::memory_order_relaxed);

  panic();
}

void AcnaPlaitboxAudioProcessor::releaseResources() {
  voiceManager_.reset();
}

bool AcnaPlaitboxAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
  const auto& out = layouts.getMainOutputChannelSet();
  if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) {
    return false;
  }
  // Instrument: no audio input.
  return layouts.getMainInputChannelSet().isDisabled();
}

void AcnaPlaitboxAudioProcessor::handleMidiMessage(const juce::MidiMessage& message) {
  if (message.isNoteOn()) {
    const int channel = juce::jlimit(1, 16, message.getChannel());
    const int note = juce::jlimit(0, 127, message.getNoteNumber());
    const int voiceIndex = routeNoteOn(channel);
    noteVoice_[static_cast<size_t>(channel - 1)][static_cast<size_t>(note)] =
        static_cast<int8_t>(voiceIndex);
    voiceManager_.voice(voiceIndex)
        .noteOn(static_cast<float>(note), message.getFloatVelocity(), 0.0f);
  } else if (message.isNoteOff()) {
    const int channel = juce::jlimit(1, 16, message.getChannel());
    const int note = juce::jlimit(0, 127, message.getNoteNumber());
    auto& slot = noteVoice_[static_cast<size_t>(channel - 1)][static_cast<size_t>(note)];
    if (slot >= 0) {
      voiceManager_.voice(slot).noteOff();
      slot = -1;
    }
  } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
    panic();
  }
}

int AcnaPlaitboxAudioProcessor::routeNoteOn(int channel) {
  if (midiMode() == 0) {
    return channel - 1;
  }

  // Round robin over enabled voices, so a keyboard or the host's MIDI clip
  // spreads across the whole ensemble instead of hammering voice 1.
  for (int i = 0; i < acna::kMaxVoices; ++i) {
    const int candidate = (nextRoundRobinVoice_ + i) % acna::kMaxVoices;
    if (enabled_[static_cast<size_t>(candidate)].load(std::memory_order_relaxed)) {
      nextRoundRobinVoice_ = (candidate + 1) % acna::kMaxVoices;
      return candidate;
    }
  }
  const int fallback = nextRoundRobinVoice_;
  nextRoundRobinVoice_ = (nextRoundRobinVoice_ + 1) % acna::kMaxVoices;
  return fallback;
}

void AcnaPlaitboxAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                              juce::MidiBuffer& midiMessages) {
  juce::AudioProcessLoadMeasurer::ScopedTimer performanceTimer(loadMeasurer_);
  juce::ScopedNoDenormals noDenormals;

  const int numSamples = buffer.getNumSamples();
  const int numChannels = buffer.getNumChannels();

  for (int ch = 2; ch < numChannels; ++ch) {
    buffer.clear(ch, 0, numSamples);
  }

  // Merge on-screen keyboard events with host MIDI.
  keyboardState_.processNextMidiBuffer(midiMessages, 0, numSamples, true);
  for (const auto metadata : midiMessages) {
    handleMidiMessage(metadata.getMessage());
  }

  // The generator runs first: it pushes timestamped note events into the voice
  // queues, which the voices then execute sample-accurately in this block.
  advanceGenerator(buffer);

  const int capacity = static_cast<int>(interleaved_.size() / 2);
  if (capacity <= 0) {
    buffer.clear();
    return;
  }

  const float targetGain =
      juce::Decibels::decibelsToGain(
          parameters_.getRawParameterValue(kMasterGainId)->load(std::memory_order_relaxed));
  masterGain_.setTargetValue(targetGain);

  float* left = buffer.getWritePointer(0);
  float* right = numChannels > 1 ? buffer.getWritePointer(1) : nullptr;

  // Chunked so that a host handing us a block larger than the prepared size can
  // never trigger an allocation on the audio thread.
  float peak = 0.0f;
  for (int offset = 0; offset < numSamples; offset += capacity) {
    const int frames = juce::jmin(capacity, numSamples - offset);
    voiceManager_.render(interleaved_.data(), frames, 2);

    for (int i = 0; i < frames; ++i) {
      const float gain = masterGain_.getNextValue();
      const float sample = interleaved_[static_cast<size_t>(i) * 2] * gain;
      left[offset + i] = sample;
      if (right != nullptr) {
        right[offset + i] = interleaved_[static_cast<size_t>(i) * 2 + 1] * gain;
      }
      peak = juce::jmax(peak, std::abs(sample));
    }
  }

  // Safety limiter. The engine can exceed unity on dense passages (see README);
  // this keeps the host output sane without touching the engine itself.
  for (int ch = 0; ch < juce::jmin(2, numChannels); ++ch) {
    auto block = juce::dsp::AudioBlock<float>(buffer).getSingleChannelBlock(ch);
    limiter_.process(juce::dsp::ProcessContextReplacing<float>(block));
  }

  pushChronicleAudio(buffer);
  outputPeak_.store(peak, std::memory_order_relaxed);
}

void AcnaPlaitboxAudioProcessor::pushChronicleAudio(
    const juce::AudioBuffer<float>& buffer) {
  if (!capturePrepared_ || buffer.getNumChannels() < 1) {
    return;
  }
  const int numSamples = buffer.getNumSamples();
  const int capacity = static_cast<int>(captureInterleaved_.size() / 2);
  if (capacity <= 0) {
    return;
  }

  const int numChannels = juce::jmin(2, buffer.getNumChannels());
  const float* left = buffer.getReadPointer(0);
  const float* right = numChannels > 1 ? buffer.getReadPointer(1) : left;

  for (int offset = 0; offset < numSamples; offset += capacity) {
    const int frames = juce::jmin(capacity, numSamples - offset);
    for (int i = 0; i < frames; ++i) {
      captureInterleaved_[static_cast<size_t>(i) * 2] = left[offset + i];
      captureInterleaved_[static_cast<size_t>(i) * 2 + 1] = right[offset + i];
    }
    chronicle_.pushBlock(captureInterleaved_.data(), frames);
  }
}

acna::VoiceConfig AcnaPlaitboxAudioProcessor::voiceConfig(int index) const {
  std::lock_guard<std::mutex> lock(configMutex_);
  return voiceConfigs_[static_cast<size_t>(juce::jlimit(0, acna::kMaxVoices - 1, index))];
}

void AcnaPlaitboxAudioProcessor::setVoiceConfig(int index, const acna::VoiceConfig& config) {
  const int i = juce::jlimit(0, acna::kMaxVoices - 1, index);
  {
    std::lock_guard<std::mutex> lock(configMutex_);
    voiceConfigs_[static_cast<size_t>(i)] = config;
  }
  enabled_[static_cast<size_t>(i)].store(config.enabled, std::memory_order_relaxed);
  voiceManager_.voice(i).setConfig(config);
}

void AcnaPlaitboxAudioProcessor::setVoiceMute(int index, bool muted) {
  voiceManager_.setMute(index, muted);
  muted_[static_cast<size_t>(juce::jlimit(0, acna::kMaxVoices - 1, index))].store(
      muted, std::memory_order_relaxed);
}

bool AcnaPlaitboxAudioProcessor::voiceMute(int index) const {
  return muted_[static_cast<size_t>(juce::jlimit(0, acna::kMaxVoices - 1, index))].load(
      std::memory_order_relaxed);
}

void AcnaPlaitboxAudioProcessor::setVoiceSolo(int index, bool soloed) {
  voiceManager_.setSolo(index, soloed);
  soloed_[static_cast<size_t>(juce::jlimit(0, acna::kMaxVoices - 1, index))].store(
      soloed, std::memory_order_relaxed);
}

bool AcnaPlaitboxAudioProcessor::voiceSolo(int index) const {
  return soloed_[static_cast<size_t>(juce::jlimit(0, acna::kMaxVoices - 1, index))].load(
      std::memory_order_relaxed);
}

void AcnaPlaitboxAudioProcessor::setMidiMode(int mode) {
  if (auto* parameter = parameters_.getParameter(kMidiModeId)) {
    parameter->setValueNotifyingHost(
        parameter->convertTo0to1(static_cast<float>(mode == 0 ? 0 : 1)));
  }
}

int AcnaPlaitboxAudioProcessor::midiMode() const {
  if (auto* value = parameters_.getRawParameterValue(kMidiModeId)) {
    return value->load(std::memory_order_relaxed) < 0.5f ? 0 : 1;
  }
  return 1;
}

acna::MusicalIntent AcnaPlaitboxAudioProcessor::buildIntentFromParameters() const {
  auto raw = [this](const char* id, float fallback) {
    if (auto* value = parameters_.getRawParameterValue(id)) {
      return value->load(std::memory_order_relaxed);
    }
    return fallback;
  };

  acna::MusicalIntent intent;
  intent.rootNote = 45 + static_cast<int>(raw(kRootId, 0.0f));
  intent.scale = static_cast<acna::ScaleId>(
      juce::jlimit(0, 9, static_cast<int>(raw(kScaleId, 7.0f))));
  intent.density = raw(kDensityId, 55.0f) / 100.0f;
  intent.energy = raw(kEnergyId, 55.0f) / 100.0f;
  intent.complexity = raw(kComplexityId, 45.0f) / 100.0f;
  intent.stability = raw(kStabilityId, 60.0f) / 100.0f;
  intent.evolution = raw(kEvolutionId, 40.0f) / 100.0f;
  intent.swing = raw(kSwingId, 12.0f) / 100.0f;
  intent.harmonicDrift = raw(kHarmonicDriftId, 30.0f) / 100.0f;
  intent.stepsPerBeat = 4;
  intent.patternBars = 2;
  return intent;
}

acna::MusicalIntent AcnaPlaitboxAudioProcessor::musicalIntent() const {
  return buildIntentFromParameters();
}

void AcnaPlaitboxAudioProcessor::setTransportPlaying(bool playing) {
  standaloneTransport_.store(playing, std::memory_order_relaxed);
}

void AcnaPlaitboxAudioProcessor::toggleTransport() {
  standaloneTransport_.store(!standaloneTransport_.load(std::memory_order_relaxed),
                             std::memory_order_relaxed);
}

void AcnaPlaitboxAudioProcessor::advanceGenerator(
    const juce::AudioBuffer<float>& buffer) {
  double bpm = 120.0;
  if (auto* value = parameters_.getRawParameterValue(kTempoId)) {
    bpm = value->load(std::memory_order_relaxed);
  }

  bool hostPlaying = false;
  bool hasHostPosition = false;
  if (auto* playHead = getPlayHead()) {
    if (auto position = playHead->getPosition()) {
      hasHostPosition = true;
      if (auto hostBpm = position->getBpm()) {
        bpm = *hostBpm;
      }
      hostPlaying = position->getIsPlaying();
    }
  }

  const bool freeRunning = wrapperType == wrapperType_Standalone ||
                           wrapperType == wrapperType_Undefined;

  const bool generate = [this] {
    if (auto* value = parameters_.getRawParameterValue(kGenerateId)) {
      return value->load(std::memory_order_relaxed) > 0.5f;
    }
    return true;
  }();

  // In a DAW the host transport always drives the generator; standalone (or
  // any context without a host transport) uses the UI transport, which starts
  // enabled so the instrument speaks as soon as it opens.
  const bool running = freeRunning
                           ? standaloneTransport_.load(std::memory_order_relaxed)
                           : (hostPlaying ||
                              standaloneTransport_.load(std::memory_order_relaxed));
  juce::ignoreUnused(hasHostPosition);

  generator_.setTempo(bpm);
  generator_.setRunning(running);
  generator_.setGenerating(generate);

  auto raw = [this](const char* id, float fallback) {
    if (auto* value = parameters_.getRawParameterValue(id)) {
      return value->load(std::memory_order_relaxed);
    }
    return fallback;
  };
  generator_.setEvolution(raw("arc", 60.0f), raw("structure", 50.0f) / 100.0f,
                          raw("memory", 25.0f) / 100.0f);

  const acna::MusicalIntent intent = buildIntentFromParameters();
  if (!intentValid_ ||
      std::memcmp(&intent, &lastSentIntent_, sizeof(intent)) != 0) {
    if (generator_.setIntent(intent)) {
      lastSentIntent_ = intent;
      intentValid_ = true;
    }
  }

  generator_.render(voiceManager_, buffer.getNumSamples());
  lastTempo_ = bpm;
}


void AcnaPlaitboxAudioProcessor::randomiseVoice(int index, float amount) {
  const int i = juce::jlimit(0, acna::kMaxVoices - 1, index);
  const float t = juce::jlimit(0.0f, 1.0f, amount);

  auto blend = [this, t](float current, float lo, float hi) {
    const float target = lo + (hi - lo) * randomRng_.uniform();
    return current + (target - current) * t;
  };

  acna::VoiceConfig config = voiceConfig(i);
  config.harmonics = juce::jlimit(0.0f, 1.0f, blend(config.harmonics, 0.05f, 0.95f));
  config.timbre = juce::jlimit(0.0f, 1.0f, blend(config.timbre, 0.05f, 0.95f));
  config.morph = juce::jlimit(0.0f, 1.0f, blend(config.morph, 0.05f, 0.95f));
  config.decay = juce::jlimit(0.05f, 0.95f, blend(config.decay, 0.15f, 0.85f));
  config.lpgColour = juce::jlimit(0.0f, 1.0f, blend(config.lpgColour, 0.1f, 0.9f));
  config.pan = juce::jlimit(-1.0f, 1.0f, blend(config.pan, -0.9f, 0.9f));
  config.auxSend = juce::jlimit(0.0f, 1.0f, blend(config.auxSend, 0.05f, 0.5f));
  setVoiceConfig(i, config);
}

void AcnaPlaitboxAudioProcessor::randomiseAll() {
  for (int i = 0; i < acna::kMaxVoices; ++i) {
    randomiseVoice(i, 0.65f);
  }
  generator_.setSeed(randomRng_.next());
}

double AcnaPlaitboxAudioProcessor::captureWindowSeconds() const {
  int index = 1;
  if (auto* value = parameters_.getRawParameterValue("captureWindow")) {
    index = static_cast<int>(value->load(std::memory_order_relaxed));
  }
  static const double kWindows[] = {30.0, 60.0, 300.0, 900.0, 1800.0};
  return kWindows[juce::jlimit(0, 4, index)];
}

double AcnaPlaitboxAudioProcessor::captureLengthSeconds() const {
  int index = 1;
  if (auto* value = parameters_.getRawParameterValue("captureLength")) {
    index = static_cast<int>(value->load(std::memory_order_relaxed));
  }
  static const double kLengths[] = {15.0, 30.0, 60.0, 120.0};
  return kLengths[juce::jlimit(0, 3, index)];
}

void AcnaPlaitboxAudioProcessor::syncCaptureSettings() {
  const double window = captureWindowSeconds();
  if (std::abs(window - captureWindowCached_) > 0.5) {
    captureWindowCached_ = window;
    if (capturePrepared_) {
      chronicle_.setWindowSeconds(window);
    }
  }
  if (auto* value = parameters_.getRawParameterValue("autoCapture")) {
    chronicle_.setAutoCapture(value->load(std::memory_order_relaxed) > 0.5f);
  }
}

std::vector<uint8_t> AcnaPlaitboxAudioProcessor::serialiseState() {
  juce::MemoryBlock block;
  getStateInformation(block);
  const auto* begin = static_cast<const uint8_t*>(block.getData());
  return std::vector<uint8_t>(begin, begin + block.getSize());
}

void AcnaPlaitboxAudioProcessor::captureMoment() {
  if (!capturePrepared_) {
    return;
  }
  const std::vector<uint8_t> state = serialiseState();
  const juce::String name =
      "Moment " + juce::Time::getCurrentTime().formatted("%H:%M:%S");
  chronicle_.requestCapture(captureLengthSeconds(), state, name.toStdString(),
                            "moment", generator_.currentBar(),
                            generator_.seed());
}

void AcnaPlaitboxAudioProcessor::developBranch() {
  if (!capturePrepared_) {
    return;
  }
  const std::vector<uint8_t> state = serialiseState();
  const juce::String name =
      "Branch " + juce::Time::getCurrentTime().formatted("%H:%M:%S");
  chronicle_.requestCapture(captureLengthSeconds(), state, name.toStdString(),
                            "branch", generator_.currentBar(),
                            generator_.seed());
}

void AcnaPlaitboxAudioProcessor::setContinuousCapture(bool on) {
  if (on) {
    chronicle_.startContinuous(serialiseState(), generator_.currentBar(),
                               generator_.seed());
  } else {
    chronicle_.stopContinuous();
  }
}

bool AcnaPlaitboxAudioProcessor::loadCapture(const acna::CaptureInfo& info) {
  std::vector<uint8_t> state;
  if (!chronicle_.loadState(info, state)) {
    return false;
  }
  setTransportPlaying(false);
  setContinuousCapture(false);
  panic();
  setStateInformation(state.data(), static_cast<int>(state.size()));
  lastSentIntent_ = buildIntentFromParameters();
  intentValid_ = true;
  return true;
}

void AcnaPlaitboxAudioProcessor::deleteCapture(const acna::CaptureInfo& info) {
  const juce::File wav(juce::String(info.wavPath));
  juce::File meta = wav.getParentDirectory().getChildFile(
      wav.getFileNameWithoutExtension() + ".meta");
  wav.deleteFile();
  meta.deleteFile();
  if (!info.statePath.empty()) {
    juce::File state(juce::String(info.statePath));
    state.deleteFile();
  }
}

void AcnaPlaitboxAudioProcessor::revealCaptureFolder() const {
  const juce::File folder(juce::String(chronicle_.directory()));
  if (folder.isDirectory()) {
    folder.revealToUser();
  } else {
    folder.getParentDirectory().revealToUser();
  }
}

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------

void AcnaPlaitboxAudioProcessor::startExport(int bars, bool stems, bool midi,
                                             bool loops, int format,
                                             int variations) {
  if (exportRunning_.load(std::memory_order_relaxed)) {
    return;
  }
  if (exportThread_.joinable()) {
    exportThread_.join();
  }

  acna::ExportSettings settings;
  settings.bars = juce::jlimit(1, 512, bars);
  settings.bpm = std::max(20.0, generator_.tempo());
  settings.sampleRate = currentSampleRate_;
  settings.stems = stems;
  settings.midi = midi;
  settings.loops = loops;
  settings.format = static_cast<acna::ExportFileFormat>(juce::jlimit(0, 2, format));
  settings.variations = juce::jlimit(1, 8, variations);
  settings.seed = generator_.seed();
  settings.intent = buildIntentFromParameters();
  settings.arcMinutes = generator_.arcMinutes();
  settings.structure = generator_.structureAmount();
  settings.memory = generator_.memoryAmount();
  settings.masterGainDb = [this] {
    if (auto* value = parameters_.getRawParameterValue("masterGain")) {
      return static_cast<double>(value->load(std::memory_order_relaxed));
    }
    return -6.0;
  }();

  settings.voices.reserve(acna::kMaxVoices);
  for (int i = 0; i < acna::kMaxVoices; ++i) {
    settings.voices.push_back(voiceConfig(i));
  }
  {
    std::lock_guard<std::mutex> lock(arrangementMutex_);
    settings.scenes.reserve(arrangementScenes_.size());
    for (const auto& scene : arrangementScenes_) {
      acna::ArrangementSceneSetting converted;
      converted.section = scene.section;
      converted.bars = scene.bars;
      settings.scenes.push_back(converted);
    }
    settings.arrangementEnabled = arrangementEnabledSetting_;
    settings.arrangementLoop = arrangementLoopSetting_;
  }
  settings.pluginState = serialiseState();

  const std::string directory = exportDirectory_;
  {
    std::lock_guard<std::mutex> lock(exportStateMutex_);
    exportState_ = ExportState{};
    exportState_.running = true;
  }
  exportProgress_.store(0.0f, std::memory_order_relaxed);
  exportCancel_.store(false, std::memory_order_relaxed);
  exportRunning_.store(true, std::memory_order_relaxed);

  exportThread_ = std::thread([this, settings, directory] {
    acna::OfflineRenderer renderer;
    const auto result = renderer.render(
        settings, directory,
        [this](float progress) {
          exportProgress_.store(progress, std::memory_order_relaxed);
        },
        [this] { return exportCancel_.load(std::memory_order_relaxed); });

    std::lock_guard<std::mutex> lock(exportStateMutex_);
    exportState_.running = false;
    exportState_.finished = true;
    exportState_.ok = result.ok;
    exportState_.cancelled = result.cancelled;
    exportState_.folder = result.folder;
    exportState_.error = result.error;
    exportState_.midiNotes = result.midiNotes;
    exportState_.seconds = result.seconds;
    exportState_.sections = result.sections;
    exportRunning_.store(false, std::memory_order_relaxed);
    exportProgress_.store(1.0f, std::memory_order_relaxed);
  });
}

void AcnaPlaitboxAudioProcessor::cancelExport() {
  exportCancel_.store(true, std::memory_order_relaxed);
}

AcnaPlaitboxAudioProcessor::ExportState AcnaPlaitboxAudioProcessor::exportState() const {
  std::lock_guard<std::mutex> lock(exportStateMutex_);
  ExportState state = exportState_;
  state.running = exportRunning_.load(std::memory_order_relaxed);
  state.progress = exportProgress_.load(std::memory_order_relaxed);
  return state;
}

std::vector<std::string> AcnaPlaitboxAudioProcessor::exportFolders() const {
  std::vector<std::string> folders;
  std::error_code ec;
  const std::filesystem::path dir(exportDirectory_);
  if (!std::filesystem::exists(dir, ec)) {
    return folders;
  }
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (entry.is_directory() &&
        std::filesystem::exists(entry.path() / "manifest.json", ec)) {
      folders.push_back(entry.path().filename().string());
    }
  }
  std::sort(folders.begin(), folders.end(), std::greater<std::string>());
  return folders;
}

void AcnaPlaitboxAudioProcessor::revealExportsFolder() const {
  const juce::File folder{juce::String(exportDirectory_)};
  if (folder.isDirectory()) {
    folder.revealToUser();
  } else {
    folder.getParentDirectory().revealToUser();
  }
}

// ---------------------------------------------------------------------------
// Arrangement (M6)
// ---------------------------------------------------------------------------

std::vector<acna::GenerativeEngine::Scene>
AcnaPlaitboxAudioProcessor::arrangement() const {
  std::lock_guard<std::mutex> lock(arrangementMutex_);
  return arrangementScenes_;
}

void AcnaPlaitboxAudioProcessor::setArrangement(
    const std::vector<acna::GenerativeEngine::Scene>& scenes, bool enabled,
    bool loop) {
  {
    std::lock_guard<std::mutex> lock(arrangementMutex_);
    arrangementScenes_ = scenes;
    arrangementEnabledSetting_ = enabled;
    arrangementLoopSetting_ = loop;
  }
  arrangementDirty_.store(true, std::memory_order_release);
  syncArrangement();
}

void AcnaPlaitboxAudioProcessor::syncArrangement() {
  if (!arrangementDirty_.load(std::memory_order_acquire)) {
    return;
  }
  std::vector<acna::GenerativeEngine::Scene> scenes;
  bool enabled = false;
  bool loop = true;
  {
    std::lock_guard<std::mutex> lock(arrangementMutex_);
    scenes = arrangementScenes_;
    enabled = arrangementEnabledSetting_;
    loop = arrangementLoopSetting_;
  }
  if (generator_.setArrangement(scenes, enabled, loop)) {
    arrangementDirty_.store(false, std::memory_order_release);
  }
}

// ---------------------------------------------------------------------------
// Project archive
// ---------------------------------------------------------------------------

bool AcnaPlaitboxAudioProcessor::saveProject(const std::string& path) {
  const std::vector<uint8_t> state = serialiseState();

  const auto scenes = arrangement();
  juce::String manifest;
  manifest << "{\n";
  manifest << "  \"product\": \"ACNA PLAITBOX\",\n";
  manifest << "  \"version\": 1,\n";
  manifest << "  \"name\": \""
           << juce::File(juce::String(path)).getFileNameWithoutExtension()
           << "\",\n";
  manifest << "  \"created\": " << juce::Time::getCurrentTime().toMilliseconds()
           << ",\n";
  manifest << "  \"seed\": " << generator_.seed() << ",\n";
  manifest << "  \"tempo\": " << generator_.tempo() << ",\n";
  manifest << "  \"bar\": " << generator_.currentBar() << ",\n";
  manifest << "  \"scenes\": " << static_cast<int>(scenes.size()) << ",\n";
  manifest << "  \"captures\": " << static_cast<int>(chronicle_.captures().size())
           << "\n";
  manifest << "}\n";

  juce::String voices;
  voices << "{\n  \"voices\": [\n";
  for (int i = 0; i < acna::kMaxVoices; ++i) {
    const auto config = voiceConfig(i);
    voices << "    {\"index\": " << i << ", \"model\": "
           << acna::modelInfo(config.model).name << ", \"level\": " << config.level
           << ", \"pan\": " << config.pan << "}"
           << (i + 1 < acna::kMaxVoices ? ",\n" : "\n");
  }
  voices << "  ]\n}\n";

  return acna::writeProjectArchive(path, state, manifest.toStdString(),
                                   voices.toStdString());
}

bool AcnaPlaitboxAudioProcessor::loadProject(const std::string& path) {
  std::vector<uint8_t> state;
  if (!acna::readProjectArchive(path, state) || state.empty()) {
    return false;
  }
  setTransportPlaying(false);
  setContinuousCapture(false);
  panic();
  setStateInformation(state.data(), static_cast<int>(state.size()));
  lastSentIntent_ = buildIntentFromParameters();
  intentValid_ = true;
  syncArrangement();
  return true;
}

void AcnaPlaitboxAudioProcessor::panic() {  for (int i = 0; i < acna::kMaxVoices; ++i) {
    voiceManager_.voice(i).allNotesOff();
    voiceManager_.voice(i).noteOff();
  }
  for (auto& channel : noteVoice_) {
    channel.fill(-1);
  }
  keyboardState_.reset();
}

void AcnaPlaitboxAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
  juce::ValueTree root(kRootTreeType);
  root.setProperty("stateVersion", kStateVersion, nullptr);
  root.setProperty("midiMode", midiMode(), nullptr);
  root.setProperty("seed", static_cast<int>(generator_.seed()), nullptr);

  juce::ValueTree voicesTree(kVoicesTreeType);
  {
    std::lock_guard<std::mutex> lock(configMutex_);
    for (int i = 0; i < acna::kMaxVoices; ++i) {
      const acna::VoiceConfig& c = voiceConfigs_[static_cast<size_t>(i)];
      juce::ValueTree voice(kVoiceTreeType);
      voice.setProperty("index", i, nullptr);
      voice.setProperty("enabled", c.enabled, nullptr);
      voice.setProperty("model", c.model, nullptr);
      voice.setProperty("role", static_cast<int>(c.role), nullptr);
      voice.setProperty("triggerMode", static_cast<int>(c.triggerMode), nullptr);
      voice.setProperty("gateMode", static_cast<int>(c.gateMode), nullptr);
      voice.setProperty("harmonics", c.harmonics, nullptr);
      voice.setProperty("timbre", c.timbre, nullptr);
      voice.setProperty("morph", c.morph, nullptr);
      voice.setProperty("decay", c.decay, nullptr);
      voice.setProperty("lpgColour", c.lpgColour, nullptr);
      voice.setProperty("level", c.level, nullptr);
      voice.setProperty("pan", c.pan, nullptr);
      voice.setProperty("auxSend", c.auxSend, nullptr);
      voice.setProperty("mute", voiceMute(i), nullptr);
      voice.setProperty("solo", voiceSolo(i), nullptr);
      voicesTree.appendChild(voice, nullptr);
    }
  }
  root.appendChild(voicesTree, nullptr);
  root.appendChild(parameters_.copyState(), nullptr);

  juce::ValueTree arrangementTree("ARRANGEMENT");
  {
    std::lock_guard<std::mutex> lock(arrangementMutex_);
    arrangementTree.setProperty("enabled", arrangementEnabledSetting_, nullptr);
    arrangementTree.setProperty("loop", arrangementLoopSetting_, nullptr);
    for (const auto& scene : arrangementScenes_) {
      juce::ValueTree sceneTree("SCENE");
      sceneTree.setProperty("section", scene.section, nullptr);
      sceneTree.setProperty("bars", scene.bars, nullptr);
      arrangementTree.appendChild(sceneTree, nullptr);
    }
  }
  root.appendChild(arrangementTree, nullptr);

  if (auto xml = root.createXml()) {
    copyXmlToBinary(*xml, destData);
  }
}

void AcnaPlaitboxAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr) {
    return;
  }
  auto root = juce::ValueTree::fromXml(*xml);
  if (!root.isValid() || !root.hasType(kRootTreeType)) {
    return;
  }

  if (auto params = root.getChildWithName(parameters_.state.getType()); params.isValid()) {
    parameters_.replaceState(params);
  }

  if (root.hasProperty("seed")) {
    generator_.setSeed(static_cast<uint32_t>(static_cast<int>(root.getProperty("seed"))));
  }

  auto voicesTree = root.getChildWithName(kVoicesTreeType);
  if (voicesTree.isValid()) {    for (int i = 0; i < voicesTree.getNumChildren(); ++i) {
      auto voice = voicesTree.getChild(i);
      const int index = static_cast<int>(voice.getProperty("index", i));
      if (index < 0 || index >= acna::kMaxVoices) {
        continue;
      }

      acna::VoiceConfig c = voiceConfig(index);
      c.enabled = voice.getProperty("enabled", c.enabled);
      c.model = juce::jlimit(0, acna::kModelCount - 1,
                             static_cast<int>(voice.getProperty("model", c.model)));
      c.role = static_cast<acna::VoiceRole>(
          static_cast<int>(voice.getProperty("role", static_cast<int>(c.role))));
      c.triggerMode = static_cast<acna::TriggerMode>(static_cast<int>(
          voice.getProperty("triggerMode", static_cast<int>(c.triggerMode))));
      c.gateMode = static_cast<acna::GateMode>(
          static_cast<int>(voice.getProperty("gateMode", static_cast<int>(c.gateMode))));
      c.harmonics = voice.getProperty("harmonics", c.harmonics);
      c.timbre = voice.getProperty("timbre", c.timbre);
      c.morph = voice.getProperty("morph", c.morph);
      c.decay = voice.getProperty("decay", c.decay);
      c.lpgColour = voice.getProperty("lpgColour", c.lpgColour);
      c.level = voice.getProperty("level", c.level);
      c.pan = voice.getProperty("pan", c.pan);
      c.auxSend = voice.getProperty("auxSend", c.auxSend);
      setVoiceConfig(index, c);

      setVoiceMute(index, static_cast<bool>(voice.getProperty("mute", false)));
      setVoiceSolo(index, static_cast<bool>(voice.getProperty("solo", false)));
    }
  }

  if (auto arrangementTree = root.getChildWithName("ARRANGEMENT");
      arrangementTree.isValid()) {
    std::vector<acna::GenerativeEngine::Scene> scenes;
    for (int i = 0; i < arrangementTree.getNumChildren(); ++i) {
      auto sceneTree = arrangementTree.getChild(i);
      acna::GenerativeEngine::Scene scene;
      scene.section = juce::jlimit(0, 4, static_cast<int>(
                                            sceneTree.getProperty("section", 1)));
      scene.bars = juce::jlimit(1, 256, static_cast<int>(
                                           sceneTree.getProperty("bars", 8)));
      scenes.push_back(scene);
    }
    setArrangement(scenes,
                   static_cast<bool>(arrangementTree.getProperty("enabled", false)),
                   static_cast<bool>(arrangementTree.getProperty("loop", true)));
  }
}
juce::AudioProcessorEditor* AcnaPlaitboxAudioProcessor::createEditor() {
  return new AcnaPlaitboxAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new AcnaPlaitboxAudioProcessor();
}
