#pragma once

#include <array>
#include <atomic>
#include <mutex>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include "Core/Types.h"
#include "DSP/VoiceManager.h"

// JUCE glue around the ACNA engine.
//
// This class deliberately contains no synthesis code: it translates host/MIDI
// events into the same noteOn/noteOff/parameter surface used by the offline
// tools, and hands audio to acna::VoiceManager. The engine stays testable
// without JUCE, which is why the DSP suite and soak test live outside this
// translation unit.
class AcnaPlaitboxAudioProcessor : public juce::AudioProcessor {
 public:
  AcnaPlaitboxAudioProcessor();
  ~AcnaPlaitboxAudioProcessor() override;

  // ---- AudioProcessor ---------------------------------------------------
  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override;
  void processBlock(juce::AudioBuffer<float>& buffer,
                    juce::MidiBuffer& midiMessages) override;
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return "ACNA PLAITBOX"; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 20.0; }

  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return "Init"; }
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  // ---- Editor / host facing API ----------------------------------------
  acna::VoiceManager& voices() { return voiceManager_; }
  juce::AudioProcessorValueTreeState& parameters() { return parameters_; }
  juce::MidiKeyboardState& keyboardState() { return keyboardState_; }

  acna::VoiceConfig voiceConfig(int index) const;
  void setVoiceConfig(int index, const acna::VoiceConfig& config);
  void setVoiceMute(int index, bool muted);
  bool voiceMute(int index) const;
  void setVoiceSolo(int index, bool soloed);
  bool voiceSolo(int index) const;

  // 0 = one voice per MIDI channel, 1 = round robin across all voices.
  void setMidiMode(int mode);
  int midiMode() const;

  void panic();
  float outputPeak() const { return outputPeak_.load(std::memory_order_relaxed); }
  double cpuUsage() const { return loadMeasurer_.getLoadAsProportion(); }

  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

 private:
  int routeNoteOn(int channel);
  void handleMidiMessage(const juce::MidiMessage& message);
  void applyDefaultVoiceSetup();

  acna::VoiceManager voiceManager_;
  juce::AudioProcessorValueTreeState parameters_;
  juce::MidiKeyboardState keyboardState_;
  juce::AudioProcessLoadMeasurer loadMeasurer_;

  std::vector<float> interleaved_;
  juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> masterGain_;
  juce::dsp::Limiter<float> limiter_;
  std::atomic<float> outputPeak_{0.0f};

  mutable std::mutex configMutex_;  // guards voiceConfigs_ for state save / UI reads
  std::array<acna::VoiceConfig, acna::kMaxVoices> voiceConfigs_{};
  std::array<std::atomic<bool>, acna::kMaxVoices> enabled_{};
  std::array<std::atomic<bool>, acna::kMaxVoices> muted_{};
  std::array<std::atomic<bool>, acna::kMaxVoices> soloed_{};

  // MIDI routing state (audio thread).
  std::array<std::array<int8_t, 128>, 16> noteVoice_{};
  int nextRoundRobinVoice_ = 0;

  double currentSampleRate_ = 48000.0;
  int currentBlockSize_ = 512;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AcnaPlaitboxAudioProcessor)
};
