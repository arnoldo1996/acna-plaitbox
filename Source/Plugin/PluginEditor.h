#pragma once

#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

// Console-style editor: top navigation, generation visualiser, 16-voice
// console surface and a selected-voice inspector. All implementation details
// live in the .cpp behind a pimpl so the header stays stable.
class AcnaPlaitboxAudioProcessorEditor : public juce::AudioProcessorEditor,
                                         private juce::Timer {
 public:
  explicit AcnaPlaitboxAudioProcessorEditor(AcnaPlaitboxAudioProcessor& processor);
  ~AcnaPlaitboxAudioProcessorEditor() override;

  void paint(juce::Graphics& g) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress& key) override;

 private:
  void timerCallback() override;

  struct Impl;
  std::unique_ptr<Impl> impl_;
  AcnaPlaitboxAudioProcessor& processor_;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AcnaPlaitboxAudioProcessorEditor)
};
