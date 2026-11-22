#pragma once

#include <array>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include "Core/Types.h"
#include "DSP/VoiceManager.h"
#include "Capture/Chronicle.h"
#include "Export/OfflineRenderer.h"
#include "Generation/GenerativeEngine.h"
#include "Generation/Musical.h"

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

  // ---- generation -------------------------------------------------------
  acna::GenerativeEngine& generator() { return generator_; }
  const acna::GenerativeEngine& generator() const { return generator_; }

  // The intent shown in the UI. Built from the automatable parameters.
  acna::MusicalIntent musicalIntent() const;

  void setTransportPlaying(bool playing);
  bool transportPlaying() const {
    return standaloneTransport_.load(std::memory_order_relaxed);
  }
  void toggleTransport();

  // ---- randomisation ----------------------------------------------------
  // Randomises the sound of one voice (keeping model and role) or the whole
  // ensemble plus a fresh musical seed.
  void randomiseVoice(int index, float amount = 1.0f);
  void randomiseAll();

  // ---- Chronicle (M4) ---------------------------------------------------
  acna::Chronicle& chronicle() { return chronicle_; }
  const acna::Chronicle& chronicle() const { return chronicle_; }
  std::vector<acna::CaptureInfo> captures() const { return chronicle_.captures(); }

  void captureMoment();
  void developBranch();
  void setContinuousCapture(bool on);
  bool continuousCapture() const { return chronicle_.continuousActive(); }
  bool loadCapture(const acna::CaptureInfo& info);
  void deleteCapture(const acna::CaptureInfo& info);
  void revealCaptureFolder() const;

  // Applies capture settings from the parameters. Call from the message thread.
  void syncCaptureSettings();

  // ---- export (M5) ------------------------------------------------------
  struct ExportState {
    bool running = false;
    float progress = 0.0f;
    bool finished = false;
    bool ok = false;
    bool cancelled = false;
    std::string folder;
    std::string error;
    int midiNotes = 0;
    double seconds = 0.0;
    std::vector<acna::SectionSpan> sections;
  };

  void startExport(int bars, bool stems, bool midi, bool loops, int format,
                   int variations);
  void cancelExport();
  bool exportRunning() const { return exportRunning_.load(std::memory_order_relaxed); }
  float exportProgress() const {
    return exportProgress_.load(std::memory_order_relaxed);
  }
  ExportState exportState() const;
  std::vector<std::string> exportFolders() const;
  void revealExportsFolder() const;

  // ---- arrangement (M6) -------------------------------------------------
  std::vector<acna::GenerativeEngine::Scene> arrangement() const;
  bool arrangementEnabled() const { return arrangementEnabledSetting_; }
  bool arrangementLoop() const { return arrangementLoopSetting_; }
  void setArrangement(const std::vector<acna::GenerativeEngine::Scene>& scenes,
                      bool enabled, bool loop);
  void syncArrangement();

  // ---- project archive (.acnap) -----------------------------------------
  bool saveProject(const std::string& path);
  bool loadProject(const std::string& path);

  void panic();
  float outputPeak() const { return outputPeak_.load(std::memory_order_relaxed); }
  double cpuUsage() const { return loadMeasurer_.getLoadAsProportion(); }

  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

 private:
  int routeNoteOn(int channel);
  void handleMidiMessage(const juce::MidiMessage& message);
  void applyDefaultVoiceSetup();
  acna::MusicalIntent buildIntentFromParameters() const;
  void advanceGenerator(const juce::AudioBuffer<float>& buffer);
  void pushChronicleAudio(const juce::AudioBuffer<float>& buffer);
  std::vector<uint8_t> serialiseState();
  double captureLengthSeconds() const;
  double captureWindowSeconds() const;

  acna::VoiceManager voiceManager_;
  acna::GenerativeEngine generator_;
  acna::Chronicle chronicle_;
  juce::AudioProcessorValueTreeState parameters_;
  juce::MidiKeyboardState keyboardState_;
  juce::AudioProcessLoadMeasurer loadMeasurer_;

  std::vector<float> captureInterleaved_;
  double captureWindowCached_ = -1.0;
  bool capturePrepared_ = false;

  std::string exportDirectory_;
  std::thread exportThread_;
  std::atomic<bool> exportRunning_{false};
  std::atomic<bool> exportCancel_{false};
  std::atomic<float> exportProgress_{0.0f};
  mutable std::mutex exportStateMutex_;
  ExportState exportState_;

  mutable std::mutex arrangementMutex_;
  std::vector<acna::GenerativeEngine::Scene> arrangementScenes_;
  bool arrangementEnabledSetting_ = false;
  bool arrangementLoopSetting_ = true;
  std::atomic<bool> arrangementDirty_{false};

  std::atomic<bool> standaloneTransport_{false};
  acna::MusicalIntent lastSentIntent_{};
  acna::Rng randomRng_{0x51ed270bu};
  bool intentValid_ = false;
  double lastTempo_ = 0.0;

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
