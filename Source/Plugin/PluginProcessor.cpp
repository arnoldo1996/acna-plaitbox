#include "PluginProcessor.h"

#include <cmath>
#include <mutex>

#include "PluginEditor.h"

namespace {
constexpr const char* kMasterGainId = "masterGain";
constexpr const char* kMidiModeId = "midiMode";
constexpr const char* kVoiceTreeType = "VOICE";
constexpr const char* kVoicesTreeType = "VOICES";
constexpr const char* kRootTreeType = "ACNA_PLAITBOX";
constexpr int kStateVersion = 1;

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
    enabled_[static_cast<size_t>(i)].store(true);
    muted_[static_cast<size_t>(i)].store(false);
    soloed_[static_cast<size_t>(i)].store(false);
  }

  applyDefaultVoiceSetup();

  // Default is modest headroom: a dense 16-voice Plaits ensemble can exceed
  // unity on the float bus, and the limiter is only a safety net.
  if (auto* gain = parameters_.getParameter(kMasterGainId)) {
    gain->setValueNotifyingHost(gain->convertTo0to1(-6.0f));
  }

  limiter_.setThreshold(0.95f);
  limiter_.setRelease(80.0f);
}

AcnaPlaitboxAudioProcessor::~AcnaPlaitboxAudioProcessor() = default;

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

  outputPeak_.store(peak, std::memory_order_relaxed);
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

void AcnaPlaitboxAudioProcessor::panic() {
  for (int i = 0; i < acna::kMaxVoices; ++i) {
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

  auto voicesTree = root.getChildWithName(kVoicesTreeType);
  if (voicesTree.isValid()) {
    for (int i = 0; i < voicesTree.getNumChildren(); ++i) {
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
}
juce::AudioProcessorEditor* AcnaPlaitboxAudioProcessor::createEditor() {
  return new AcnaPlaitboxAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new AcnaPlaitboxAudioProcessor();
}
