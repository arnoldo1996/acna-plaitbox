#include "PluginEditor.h"

namespace {

const auto kBackground = juce::Colour::fromRGB(18, 21, 26);
const auto kPanel = juce::Colour::fromRGB(28, 32, 39);
const auto kPanelAlt = juce::Colour::fromRGB(34, 39, 47);
const auto kAccent = juce::Colour::fromRGB(64, 214, 198);
const auto kAccentDim = juce::Colour::fromRGB(38, 120, 116);
const auto kText = juce::Colour::fromRGB(226, 232, 240);
const auto kTextDim = juce::Colour::fromRGB(138, 148, 162);
const auto kMute = juce::Colour::fromRGB(226, 106, 106);
const auto kSolo = juce::Colour::fromRGB(232, 190, 92);

juce::Font font(float height, bool bold = false) {
  auto options = juce::FontOptions().withHeight(height);
  if (bold) {
    options = options.withStyle("Bold");
  }
  return juce::Font(options);
}

juce::String voiceRoleName(acna::VoiceRole role) {
  switch (role) {
    case acna::VoiceRole::Drone: return "DRONE";
    case acna::VoiceRole::Bass: return "BASS";
    case acna::VoiceRole::Lead: return "LEAD";
    case acna::VoiceRole::Chord: return "CHORD";
    case acna::VoiceRole::Melody: return "MELODY";
    case acna::VoiceRole::Percussion: return "PERC";
    case acna::VoiceRole::Texture: return "TEXTURE";
    case acna::VoiceRole::Experimental: return "EXPERIMENTAL";
  }
  return "VOICE";
}

// One voice strip: model, level, pan, mute/solo and gate mode. Every edit is
// published to the audio thread through the processor's lock-free path.
class VoiceCard final : public juce::Component {
 public:
  VoiceCard(AcnaPlaitboxAudioProcessor& processor, int index)
      : processor_(processor), index_(index) {
    config_ = processor_.voiceConfig(index_);

    indexLabel_.setText(juce::String(index_ + 1).paddedLeft('0', 2),
                        juce::dontSendNotification);
    indexLabel_.setFont(font(15.0f, true));
    indexLabel_.setColour(juce::Label::textColourId, kAccent);
    addAndMakeVisible(indexLabel_);

    roleLabel_.setText(voiceRoleName(config_.role), juce::dontSendNotification);
    roleLabel_.setFont(font(11.0f));
    roleLabel_.setColour(juce::Label::textColourId, kTextDim);
    roleLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(roleLabel_);

    for (int model = 0; model < acna::kModelCount; ++model) {
      const acna::ModelInfo& info = acna::modelInfo(model);
      modelBox_.addItem(juce::String(model + 1).paddedLeft('0', 2) + "  " + info.name,
                        model + 1);
    }
    modelBox_.setSelectedId(config_.model + 1, juce::dontSendNotification);
    modelBox_.onChange = [this] {
      config_.model = modelBox_.getSelectedId() - 1;
      publish();
    };
    addAndMakeVisible(modelBox_);

    level_.setSliderStyle(juce::Slider::LinearBar);
    level_.setRange(0.0, 1.0, 0.001);
    level_.setValue(config_.level, juce::dontSendNotification);
    level_.setTextValueSuffix("");
    level_.setColour(juce::Slider::trackColourId, kAccentDim);
    level_.onValueChange = [this] {
      config_.level = static_cast<float>(level_.getValue());
      publish();
    };
    addAndMakeVisible(level_);

    pan_.setSliderStyle(juce::Slider::LinearBar);
    pan_.setRange(-1.0, 1.0, 0.01);
    pan_.setValue(config_.pan, juce::dontSendNotification);
    pan_.setColour(juce::Slider::trackColourId, juce::Colour::fromRGB(70, 80, 96));
    pan_.onValueChange = [this] {
      config_.pan = static_cast<float>(pan_.getValue());
      publish();
    };
    addAndMakeVisible(pan_);

    muteButton_.setButtonText("M");
    muteButton_.setClickingTogglesState(true);
    muteButton_.setToggleState(processor_.voiceMute(index_), juce::dontSendNotification);
    muteButton_.setColour(juce::TextButton::buttonOnColourId, kMute);
    muteButton_.onClick = [this] {
      processor_.setVoiceMute(index_, muteButton_.getToggleState());
      repaint();
    };
    addAndMakeVisible(muteButton_);

    soloButton_.setButtonText("S");
    soloButton_.setClickingTogglesState(true);
    soloButton_.setToggleState(processor_.voiceSolo(index_), juce::dontSendNotification);
    soloButton_.setColour(juce::TextButton::buttonOnColourId, kSolo);
    soloButton_.onClick = [this] {
      processor_.setVoiceSolo(index_, soloButton_.getToggleState());
      repaint();
    };
    addAndMakeVisible(soloButton_);

    droneButton_.setButtonText("DRONE");
    droneButton_.setClickingTogglesState(true);
    droneButton_.setToggleState(config_.gateMode == acna::GateMode::Sustained,
                                juce::dontSendNotification);
    droneButton_.setColour(juce::TextButton::buttonOnColourId, kAccentDim);
    droneButton_.onClick = [this] {
      config_.gateMode = droneButton_.getToggleState() ? acna::GateMode::Sustained
                                                      : acna::GateMode::Enveloped;
      publish();
    };
    addAndMakeVisible(droneButton_);
  }

  void paint(juce::Graphics& g) override {
    const bool muted = muteButton_.getToggleState();
    auto bounds = getLocalBounds().toFloat().reduced(1.0f);
    g.setColour(muted ? kPanelAlt.darker(0.25f) : kPanel);
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(muted ? kMute.withAlpha(0.35f) : juce::Colour::fromRGB(48, 54, 64));
    g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
    g.setColour(kAccent.withAlpha(muted ? 0.15f : 0.55f));
    g.fillRoundedRectangle(bounds.getX() + 6.0f, bounds.getY() + 8.0f, 2.0f,
                           bounds.getHeight() - 16.0f, 1.0f);
  }

  void resized() override {
    auto area = getLocalBounds().reduced(10, 8);
    auto top = area.removeFromTop(20);
    indexLabel_.setBounds(top.removeFromLeft(28));
    roleLabel_.setBounds(top);

    area.removeFromTop(4);
    modelBox_.setBounds(area.removeFromTop(24));

    area.removeFromTop(4);
    auto sliders = area.removeFromTop(20);
    level_.setBounds(sliders.removeFromLeft(sliders.getWidth() - 86));
    sliders.removeFromLeft(6);
    pan_.setBounds(sliders);

    area.removeFromTop(5);
    auto buttons = area.removeFromTop(22);
    muteButton_.setBounds(buttons.removeFromLeft(26));
    buttons.removeFromLeft(4);
    soloButton_.setBounds(buttons.removeFromLeft(26));
    buttons.removeFromLeft(8);
    droneButton_.setBounds(buttons.removeFromLeft(62));
  }

 private:
  void publish() { processor_.setVoiceConfig(index_, config_); }

  AcnaPlaitboxAudioProcessor& processor_;
  const int index_;
  acna::VoiceConfig config_;

  juce::Label indexLabel_;
  juce::Label roleLabel_;
  juce::ComboBox modelBox_;
  juce::Slider level_;
  juce::Slider pan_;
  juce::TextButton muteButton_;
  juce::TextButton soloButton_;
  juce::TextButton droneButton_;
};

}  // namespace

AcnaPlaitboxAudioProcessorEditor::AcnaPlaitboxAudioProcessorEditor(
    AcnaPlaitboxAudioProcessor& processor)
    : AudioProcessorEditor(&processor),
      processor_(processor),
      keyboard_(processor.keyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard) {
  titleLabel_.setText("ACNA PLAITBOX", juce::dontSendNotification);
  titleLabel_.setFont(font(26.0f, true));
  titleLabel_.setColour(juce::Label::textColourId, kText);
  addAndMakeVisible(titleLabel_);

  subtitleLabel_.setText("16-voice Plaits engine  |  M1 standalone / VST3",
                         juce::dontSendNotification);
  subtitleLabel_.setFont(font(12.0f));
  subtitleLabel_.setColour(juce::Label::textColourId, kTextDim);
  addAndMakeVisible(subtitleLabel_);

  masterLabel_.setText("MASTER", juce::dontSendNotification);
  masterLabel_.setFont(font(10.0f, true));
  masterLabel_.setColour(juce::Label::textColourId, kTextDim);
  masterLabel_.setJustificationType(juce::Justification::centred);
  addAndMakeVisible(masterLabel_);

  masterGain_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
  masterGain_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 16);
  masterGain_.setColour(juce::Slider::rotarySliderFillColourId, kAccent);
  masterGain_.setColour(juce::Slider::textBoxTextColourId, kText);
  masterGain_.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
  masterGain_.setTextValueSuffix(" dB");
  addAndMakeVisible(masterGain_);
  masterAttachment_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
      processor_.parameters(), "masterGain", masterGain_);

  midiMode_.addItemList({"VOICE PER CHANNEL", "ROUND ROBIN"}, 1);
  midiMode_.setColour(juce::ComboBox::backgroundColourId, kPanelAlt);
  midiMode_.setColour(juce::ComboBox::textColourId, kText);
  midiMode_.setColour(juce::ComboBox::outlineColourId,
                      juce::Colour::fromRGB(48, 54, 64));
  addAndMakeVisible(midiMode_);
  midiAttachment_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
      processor_.parameters(), "midiMode", midiMode_);

  panicButton_.setColour(juce::TextButton::buttonColourId, kPanelAlt);
  panicButton_.setColour(juce::TextButton::textColourOffId, kText);
  panicButton_.onClick = [this] { processor_.panic(); };
  addAndMakeVisible(panicButton_);

  statusLabel_.setFont(font(11.0f));
  statusLabel_.setColour(juce::Label::textColourId, kTextDim);
  statusLabel_.setJustificationType(juce::Justification::centredRight);
  addAndMakeVisible(statusLabel_);

  keyboard_.setAvailableRange(24, 96);
  keyboard_.setKeyWidth(22.0f);
  keyboard_.setColour(juce::MidiKeyboardComponent::whiteNoteColourId,
                      juce::Colour::fromRGB(210, 216, 226));
  keyboard_.setColour(juce::MidiKeyboardComponent::blackNoteColourId,
                      juce::Colour::fromRGB(28, 32, 39));
  keyboard_.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, kAccent);
  keyboard_.setColour(juce::MidiKeyboardComponent::shadowColourId,
                      juce::Colours::transparentBlack);
  addAndMakeVisible(keyboard_);

  for (int i = 0; i < acna::kMaxVoices; ++i) {
    auto* card = new VoiceCard(processor_, i);
    cards_.add(card);
    addAndMakeVisible(card);
  }

  // Must come after all children exist: the first resized() call lays them out.
  setSize(980, 706);

  startTimerHz(15);
}

AcnaPlaitboxAudioProcessorEditor::~AcnaPlaitboxAudioProcessorEditor() {
  stopTimer();
}

void AcnaPlaitboxAudioProcessorEditor::timerCallback() {
  peak_ = juce::jmax(processor_.outputPeak(), peak_ * 0.86f);
  peakDecay_ = peak_;

  const double cpu = processor_.cpuUsage() * 100.0;
  const int active = processor_.voices().activeVoiceCount();
  statusLabel_.setText(
      juce::String::formatted("%d / 16 voices   CPU %.1f%%   peak %.1f dB", active, cpu,
                              juce::Decibels::gainToDecibels(peak_, -100.0f)),
      juce::dontSendNotification);
  repaint();

  for (int i = 0; i < cards_.size(); ++i) {
    cards_[i]->repaint();
  }
}

void AcnaPlaitboxAudioProcessorEditor::paint(juce::Graphics& g) {
  g.fillAll(kBackground);

  // Header plate.
  auto header = getLocalBounds().removeFromTop(96).toFloat();
  g.setColour(juce::Colour::fromRGB(23, 27, 33));
  g.fillRect(header);

  g.setColour(kAccent.withAlpha(0.35f));
  g.fillRect(0.0f, header.getBottom() - 1.0f, static_cast<float>(getWidth()), 1.0f);

  // Output meter inside the header, below the status line.
  const float meterX = 438.0f;
  const float meterWidth = static_cast<float>(getWidth()) - meterX - 132.0f;
  juce::Rectangle<float> meter(meterX, 82.0f, meterWidth, 5.0f);
  g.setColour(juce::Colour::fromRGB(40, 46, 55));
  g.fillRoundedRectangle(meter, 3.0f);
  const float level = juce::jlimit(0.0f, 1.0f, peakDecay_);
  if (level > 0.0f) {
    g.setColour(level > 0.98f ? kMute : kAccent);
    g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * level), 3.0f);
  }
}

void AcnaPlaitboxAudioProcessorEditor::resized() {
  auto area = getLocalBounds();

  auto header = area.removeFromTop(96).reduced(18, 10);
  auto titleArea = header.removeFromLeft(420);
  titleLabel_.setBounds(titleArea.removeFromTop(38));
  subtitleLabel_.setBounds(titleArea.removeFromTop(18));

  auto masterArea = header.removeFromRight(96);
  masterLabel_.setBounds(masterArea.removeFromTop(14));
  masterGain_.setBounds(masterArea);

  auto controls = header;
  auto topRow = controls.removeFromTop(32);
  midiMode_.setBounds(topRow.removeFromLeft(210));
  topRow.removeFromLeft(8);
  panicButton_.setBounds(topRow.removeFromLeft(78));

  controls.removeFromTop(8);
  statusLabel_.setBounds(controls.removeFromTop(18));

  auto footer = area.removeFromBottom(96);
  keyboard_.setBounds(footer.reduced(18, 12));

  auto grid = area.reduced(16, 12);
  const int columns = 4;
  const int cardWidth = grid.getWidth() / columns;
  const int cardHeight = grid.getHeight() / 4;

  for (int i = 0; i < cards_.size(); ++i) {
    const int column = i % columns;
    const int row = i / columns;
    cards_[i]->setBounds(grid.getX() + column * cardWidth,
                         grid.getY() + row * cardHeight, cardWidth, cardHeight);
    cards_[i]->setBounds(cards_[i]->getBounds().reduced(4));
  }
}
