#pragma once

#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

class AcnaPlaitboxAudioProcessorEditor : public juce::AudioProcessorEditor,
                                         private juce::Timer {
 public:
  explicit AcnaPlaitboxAudioProcessorEditor(AcnaPlaitboxAudioProcessor& processor);
  ~AcnaPlaitboxAudioProcessorEditor() override;

  void paint(juce::Graphics& g) override;
  void resized() override;

 private:
  void timerCallback() override;

  AcnaPlaitboxAudioProcessor& processor_;

  juce::Label titleLabel_;
  juce::Label subtitleLabel_;
  juce::Label masterLabel_;
  juce::Label statusLabel_;

  juce::Slider masterGain_;
  juce::ComboBox midiMode_;
  juce::TextButton panicButton_{"PANIC"};
  juce::MidiKeyboardComponent keyboard_;

  juce::OwnedArray<juce::Component> cards_;

  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterAttachment_;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> midiAttachment_;

  float peak_ = 0.0f;
  float peakDecay_ = 0.0f;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AcnaPlaitboxAudioProcessorEditor)
};
