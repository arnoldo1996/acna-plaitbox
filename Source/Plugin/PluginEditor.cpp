#include "PluginEditor.h"

#include "AcnaUserPaths.h"
#include "AcnaBrand.h"
#include "AcnaBrandTheme.h"

#include <array>
#include <cmath>
#include <mutex>
#include <functional>

namespace {

// ---------------------------------------------------------------------------
// Palette / typography
// ---------------------------------------------------------------------------

juce::Colour kBg = juce::Colour::fromRGB(11, 12, 16);
juce::Colour kPanel = juce::Colour::fromRGB(20, 22, 28);
juce::Colour kPanelAlt = juce::Colour::fromRGB(26, 29, 36);
juce::Colour kPanelDeep = juce::Colour::fromRGB(15, 16, 21);
juce::Colour kStroke = juce::Colour::fromRGB(44, 48, 58);
juce::Colour kText = juce::Colour::fromRGB(232, 234, 240);
juce::Colour kDim = juce::Colour::fromRGB(138, 143, 160);
juce::Colour kViolet = juce::Colour::fromRGB(139, 92, 246);
juce::Colour kVioletSoft = juce::Colour::fromRGB(167, 139, 250);
juce::Colour kCyan = juce::Colour::fromRGB(34, 211, 238);
juce::Colour kGreen = juce::Colour::fromRGB(74, 222, 160);
juce::Colour kRed = juce::Colour::fromRGB(244, 114, 126);

void refreshBrandPalette() {
  const auto& p = acna::brandtheme::palette();
  kBg = p.background;
  kPanel = p.surface;
  kPanelAlt = p.surfaceAlt;
  kPanelDeep = p.backgroundAlt;
  kStroke = p.border;
  kText = p.text;
  kDim = p.textMuted;
  kViolet = p.accent;
  kVioletSoft = p.accentSoft;
  kCyan = p.secondary;
  kGreen = p.success;
  kRed = p.danger;
}

struct BrandThemeInit {
  BrandThemeInit() {
    acna::brandtheme::initProduct(acna::brandtheme::Product::Plaitbox);
    refreshBrandPalette();
    acna::brandtheme::addListener([] { refreshBrandPalette(); });
  }
} brandThemeInit;

juce::Font font(float height, bool bold = false) {
  auto options = juce::FontOptions().withHeight(height);
  if (bold) {
    options = options.withStyle("Bold");
  }
  return juce::Font(options);
}

juce::String voiceRoleLabel(acna::VoiceRole role) {
  switch (role) {
    case acna::VoiceRole::Drone: return "DRONE";
    case acna::VoiceRole::Bass: return "BASS";
    case acna::VoiceRole::Lead: return "LEAD";
    case acna::VoiceRole::Chord: return "CHORD";
    case acna::VoiceRole::Melody: return "MELODY";
    case acna::VoiceRole::Percussion: return "PERC";
    case acna::VoiceRole::Texture: return "TEXTURE";
    case acna::VoiceRole::Experimental: return "EXP";
  }
  return "VOICE";
}

void drawPanel(juce::Graphics& g, juce::Rectangle<int> bounds, bool deep = false) {
  auto r = bounds.toFloat();
  g.setColour(deep ? kPanelDeep : kPanel);
  g.fillRoundedRectangle(r, 10.0f);
  g.setColour(kStroke);
  g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
}

// ---------------------------------------------------------------------------
// Look and feel
// ---------------------------------------------------------------------------

class PlaitboxLookAndFeel final : public juce::LookAndFeel_V4 {
 public:
  PlaitboxLookAndFeel() {
    setColour(juce::ComboBox::backgroundColourId, kPanelAlt);
    setColour(juce::ComboBox::textColourId, kText);
    setColour(juce::ComboBox::outlineColourId, kStroke);
    setColour(juce::ComboBox::arrowColourId, kDim);
    setColour(juce::PopupMenu::backgroundColourId, kPanelAlt);
    setColour(juce::PopupMenu::textColourId, kText);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, kViolet.withAlpha(0.35f));
    setColour(juce::TextButton::buttonColourId, kPanelAlt);
    setColour(juce::TextButton::buttonOnColourId, kViolet.withAlpha(0.7f));
    setColour(juce::TextButton::textColourOffId, kText);
    setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    setColour(juce::Label::textColourId, kText);
  }

  void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                        float position, float startAngle, float endAngle,
                        juce::Slider& slider) override {
    auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(3.0f);
    const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = startAngle + position * (endAngle - startAngle);

    juce::Path track;
    track.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                        startAngle, endAngle, true);
    g.setColour(juce::Colour::fromRGB(52, 56, 68));
    g.strokePath(track, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    juce::Path value;
    value.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                        startAngle, angle, true);
    g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
    g.strokePath(value, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    const float bodyRadius = radius * 0.68f;
    auto body = juce::Rectangle<float>(bodyRadius * 2.0f, bodyRadius * 2.0f)
                    .withCentre(centre);
    juce::ColourGradient gradient(juce::Colour::fromRGB(58, 62, 74), body.getX(),
                                  body.getY(), juce::Colour::fromRGB(24, 26, 33),
                                  body.getRight(), body.getBottom(), false);
    g.setGradientFill(gradient);
    g.fillEllipse(body);
    g.setColour(juce::Colour::fromRGB(72, 77, 92).withAlpha(0.7f));
    g.drawEllipse(body, 1.0f);

    const auto tip = centre.getPointOnCircumference(bodyRadius * 0.72f, angle);
    g.setColour(juce::Colour::fromRGB(226, 230, 240));
    g.drawLine(centre.x, centre.y, tip.x, tip.y, 1.8f);
  }

  void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                        float sliderPos, float minPos, float maxPos,
                        juce::Slider::SliderStyle style, juce::Slider& slider) override {
    if (style != juce::Slider::LinearBar) {
      LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, minPos,
                                       maxPos, style, slider);
      return;
    }

    auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                         static_cast<float>(width),
                                         static_cast<float>(height))
                      .reduced(0.0f, 2.0f);
    g.setColour(juce::Colour::fromRGB(30, 33, 41));
    g.fillRoundedRectangle(bounds, 5.0f);

    const float fraction = static_cast<float>(
        juce::jlimit(0.0, 1.0, slider.valueToProportionOfLength(slider.getValue())));
    auto filled = bounds.withWidth(bounds.getWidth() * juce::jlimit(0.0f, 1.0f, fraction));
    if (filled.getWidth() > 1.0f) {
      g.setColour(slider.findColour(juce::Slider::trackColourId));
      g.fillRoundedRectangle(filled, 5.0f);
    }
    g.setColour(kStroke.withAlpha(0.7f));
    g.drawRoundedRectangle(bounds, 5.0f, 1.0f);

    if (slider.getName().isNotEmpty()) {
      g.setColour(kText);
      g.setFont(font(10.5f));
      auto text = bounds.reduced(8.0f, 0.0f);
      g.drawText(slider.getName(), text, juce::Justification::centredLeft);
      g.setColour(kText.withAlpha(0.75f));
      g.drawText(slider.getTextFromValue(slider.getValue()), text,
                 juce::Justification::centredRight);
    }
  }

  void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                            const juce::Colour& backgroundColour, bool highlighted,
                            bool down) override {
    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    auto base = backgroundColour;
    if (down) {
      base = base.brighter(0.18f);
    } else if (highlighted) {
      base = base.brighter(0.09f);
    }
    g.setColour(base);
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(kStroke);
    g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
  }

  void drawComboBox(juce::Graphics& g, int width, int height, bool,
                    int, int, int, int, juce::ComboBox& box) override {
    auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width),
                                         static_cast<float>(height))
                      .reduced(0.5f);
    g.setColour(kPanelAlt);
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(box.hasKeyboardFocus(false) ? kViolet.withAlpha(0.8f) : kStroke);
    g.drawRoundedRectangle(bounds, 6.0f, 1.0f);

    juce::Path arrow;
    const float cx = static_cast<float>(width) - 15.0f;
    const float cy = static_cast<float>(height) * 0.5f;
    arrow.startNewSubPath(cx - 4.0f, cy - 2.0f);
    arrow.lineTo(cx, cy + 2.5f);
    arrow.lineTo(cx + 4.0f, cy - 2.0f);
    g.setColour(kDim);
    g.strokePath(arrow, juce::PathStrokeType(1.6f));
  }

  juce::Font getComboBoxFont(juce::ComboBox&) override { return font(12.0f); }
  juce::Font getPopupMenuFont() override { return font(13.0f); }
  juce::Font getTextButtonFont(juce::TextButton&, int) override { return font(12.0f, true); }
  juce::Font getLabelFont(juce::Label&) override { return font(12.0f); }
};

// ---------------------------------------------------------------------------
// Voice strip: knob + illuminated pad + number
// ---------------------------------------------------------------------------

class VoiceStrip final : public juce::Component {
 public:
  VoiceStrip(AcnaPlaitboxAudioProcessor& processor, int index,
             std::function<void(int)> onSelect)
      : processor_(processor), index_(index), onSelect_(std::move(onSelect)) {
    level_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    level_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    level_.setRange(0.0, 1.0, 0.001);
    level_.setValue(processor_.voiceConfig(index_).level, juce::dontSendNotification);
    level_.setColour(juce::Slider::rotarySliderFillColourId, kVioletSoft);
    level_.onDragStart = [this] {
      if (onSelect_) {
        onSelect_(index_);
      }
    };
    level_.onValueChange = [this] {
      acna::VoiceConfig config = processor_.voiceConfig(index_);
      config.level = static_cast<float>(level_.getValue());
      processor_.setVoiceConfig(index_, config);
    };
    addAndMakeVisible(level_);
  }

  void setSelected(bool selected) {
    selected_ = selected;
    repaint();
  }

  void updateFromProcessor() {
    const acna::VoiceConfig config = processor_.voiceConfig(index_);
    if (std::abs(level_.getValue() - config.level) > 1e-4) {
      level_.setValue(config.level, juce::dontSendNotification);
    }
    if (muted_ != processor_.voiceMute(index_)) {
      muted_ = processor_.voiceMute(index_);
      repaint();
    }
  }

  void setActivity(float activity) {
    activity_ = activity;
    repaint();
  }

  void paint(juce::Graphics& g) override {
    auto area = getLocalBounds().toFloat();

    auto pad = area.removeFromBottom(28.0f).reduced(3.0f, 2.0f);
    juce::Colour padColour = juce::Colour::fromRGB(38, 41, 50);
    if (muted_) {
      padColour = kRed.withAlpha(0.35f);
    } else if (selected_) {
      padColour = kViolet.withAlpha(0.6f + 0.3f * activity_);
    } else {
      padColour = juce::Colour::fromRGB(38, 41, 50).interpolatedWith(
          kViolet.withAlpha(0.9f), activity_ * 0.65f);
    }
    g.setColour(padColour);
    g.fillRoundedRectangle(pad, 5.0f);

    if (activity_ > 0.03f && !muted_) {
      g.setColour(kVioletSoft.withAlpha(0.22f * activity_));
      g.drawRoundedRectangle(pad.expanded(2.0f), 6.0f, 4.0f);
    }
    g.setColour(selected_ ? kVioletSoft.withAlpha(0.85f) : kStroke);
    g.drawRoundedRectangle(pad, 5.0f, selected_ ? 1.6f : 1.0f);

    auto numberArea = area.removeFromBottom(12.0f);
    g.setColour(selected_ ? kText : kDim);
    g.setFont(font(9.5f, selected_));
    g.drawText(juce::String(index_ + 1), numberArea, juce::Justification::centred);
  }

  void mouseDown(const juce::MouseEvent& event) override {
    if (onSelect_) {
      onSelect_(index_);
    }
    if (event.mods.isShiftDown()) {
      const bool newMute = !processor_.voiceMute(index_);
      processor_.setVoiceMute(index_, newMute);
      muted_ = newMute;
      repaint();
    }
  }

  void resized() override {
    auto area = getLocalBounds();
    area.removeFromBottom(42);
    level_.setBounds(area.reduced(4, 0));
  }

 private:
  AcnaPlaitboxAudioProcessor& processor_;
  const int index_;
  std::function<void(int)> onSelect_;
  juce::Slider level_;
  bool selected_ = false;
  bool muted_ = false;
  float activity_ = 0.0f;
};

// ---------------------------------------------------------------------------
// Live generation visualiser
// ---------------------------------------------------------------------------

class Visualizer final : public juce::Component {
 public:
  explicit Visualizer(AcnaPlaitboxAudioProcessor& processor)
      : processor_(processor) {
    history_.fill(0.0f);
  }

  void push(float level) {
    history_[write_] = juce::jlimit(0.0f, 1.0f, level);
    write_ = (write_ + 1) % static_cast<int>(history_.size());
    repaint();
  }

  void paint(juce::Graphics& g) override {
    auto bounds = getLocalBounds().toFloat();
    juce::Path clip;
    clip.addRoundedRectangle(bounds, 10.0f);
    juce::Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(clip);

    juce::ColourGradient backdrop(juce::Colour::fromRGB(19, 16, 32), bounds.getX(),
                                  bounds.getY(), juce::Colour::fromRGB(10, 12, 18),
                                  bounds.getRight(), bounds.getBottom(), false);
    g.setGradientFill(backdrop);
    g.fillRect(bounds);

    const int steps = 16;
    const float stepWidth = bounds.getWidth() / static_cast<float>(steps);
    for (int i = 0; i <= steps; ++i) {
      const float x = bounds.getX() + stepWidth * static_cast<float>(i);
      g.setColour(juce::Colour::fromRGB(72, 62, 108).withAlpha(0.16f));
      g.drawVerticalLine(static_cast<int>(x), bounds.getY(), bounds.getBottom());
    }
    for (int i = 1; i < 4; ++i) {
      const float y = bounds.getY() + bounds.getHeight() * static_cast<float>(i) / 4.0f;
      g.setColour(juce::Colour::fromRGB(72, 62, 108).withAlpha(0.10f));
      g.drawHorizontalLine(static_cast<int>(y), bounds.getX(), bounds.getRight());
    }

    const int count = static_cast<int>(history_.size());

    // Symmetric waveform band around the centre line.
    juce::Path wave;
    const float amplitude = bounds.getHeight() * 0.42f;
    for (int i = 0; i < count; ++i) {
      const float value = history_[static_cast<size_t>((write_ + i) % count)];
      const float x = bounds.getX() + bounds.getWidth() * static_cast<float>(i) /
                                          static_cast<float>(count - 1);
      const float y = bounds.getCentreY() - value * amplitude;
      if (i == 0) {
        wave.startNewSubPath(x, y);
      } else {
        wave.lineTo(x, y);
      }
    }
    for (int i = count - 1; i >= 0; --i) {
      const float value = history_[static_cast<size_t>((write_ + i) % count)];
      const float x = bounds.getX() + bounds.getWidth() * static_cast<float>(i) /
                                          static_cast<float>(count - 1);
      wave.lineTo(x, bounds.getCentreY() + value * amplitude);
    }
    wave.closeSubPath();

    juce::ColourGradient waveGradient(kViolet.withAlpha(0.60f), bounds.getX(),
                                      bounds.getY(), kCyan.withAlpha(0.22f),
                                      bounds.getRight(), bounds.getBottom(), false);
    g.setGradientFill(waveGradient);
    g.fillPath(wave);

    juce::Path reflection = wave;
    reflection.applyTransform(juce::AffineTransform::scale(1.0f, -0.5f, 0.0f,
                                                           bounds.getCentreY() * 1.5f));
    g.setColour(kViolet.withAlpha(0.10f));
    g.fillPath(reflection);

    const float phase = processor_.generator().stepPhase();
    const float beat = std::fmod(phase, 4.0f) / 4.0f;
    const float playheadX =
        bounds.getRight() - bounds.getWidth() * 0.02f - beat * stepWidth;
    g.setColour(kVioletSoft.withAlpha(0.75f));
    g.drawLine(playheadX, bounds.getY() + 6.0f, playheadX, bounds.getBottom() - 6.0f,
               1.4f);

    g.setColour(kDim);
    g.setFont(font(9.5f, true));
    g.drawText("LIVE GENERATION  /  AUTONOMOUS", bounds.reduced(12.0f, 8.0f),
               juce::Justification::topLeft);
    g.drawText(juce::String(processor_.generator().tempo(), 0) + " BPM   Â·   BAR " +
                   juce::String(processor_.generator().currentBar() + 1) + "   Â·   STEP " +
                   juce::String((processor_.generator().currentStep() % 16) + 1),
               bounds.reduced(12.0f, 8.0f).withTrimmedRight(6.0f),
               juce::Justification::topRight);

    if (!processor_.generator().running()) {
      g.setColour(kText.withAlpha(0.5f));
      g.setFont(font(12.0f, true));
      g.drawText("STANDBY", bounds, juce::Justification::centred);
    }
  }

 private:
  AcnaPlaitboxAudioProcessor& processor_;
  std::array<float, 256> history_{};
  int write_ = 0;
};

// ---------------------------------------------------------------------------
// Small helper widgets
// ---------------------------------------------------------------------------

class TabButton final : public juce::Button {
 public:
  explicit TabButton(const juce::String& text) : juce::Button(text) {}
  void setActive(bool active) {
    active_ = active;
    repaint();
  }
  void paintButton(juce::Graphics& g, bool highlighted, bool) override {
    auto bounds = getLocalBounds().toFloat().reduced(2.0f, 8.0f);
    if (active_) {
      g.setColour(juce::Colour::fromRGB(32, 29, 46));
      g.fillRoundedRectangle(bounds, 7.0f);
      g.setColour(kViolet.withAlpha(0.55f));
      g.drawRoundedRectangle(bounds, 7.0f, 1.0f);
    } else if (highlighted) {
      g.setColour(juce::Colour::fromRGB(26, 28, 35));
      g.fillRoundedRectangle(bounds, 7.0f);
    }
    g.setColour(active_ ? kText : kDim);
    g.setFont(font(12.5f, active_));
    g.drawText(getButtonText(), bounds, juce::Justification::centred);
  }

 private:
  bool active_ = false;
};

class PowerButton final : public juce::Button {
 public:
  PowerButton() : juce::Button("GENERATE") { setClickingTogglesState(true); }
  void paintButton(juce::Graphics& g, bool, bool) override {
    const bool on = getToggleState();
    auto bounds = getLocalBounds().toFloat().reduced(2.0f);
    g.setColour(on ? kViolet.withAlpha(0.9f) : juce::Colour::fromRGB(32, 35, 44));
    g.fillRoundedRectangle(bounds, 9.0f);
    g.setColour(on ? kVioletSoft : kStroke);
    g.drawRoundedRectangle(bounds, 9.0f, 1.2f);
    if (on) {
      g.setColour(kViolet.withAlpha(0.22f));
      g.drawRoundedRectangle(bounds.expanded(3.0f), 11.0f, 1.0f);
    }
    g.setColour(on ? juce::Colours::white : kDim);
    g.setFont(font(12.0f, true));
    g.drawText(getButtonText(), bounds, juce::Justification::centred);
  }
};

class IconButton final : public juce::Button {
 public:
  explicit IconButton(const juce::String& glyph) : juce::Button(glyph) {}
  void paintButton(juce::Graphics& g, bool highlighted, bool) override {
    auto bounds = getLocalBounds().toFloat().reduced(2.0f);
    g.setColour(highlighted ? juce::Colour::fromRGB(34, 37, 45)
                            : juce::Colour::fromRGB(24, 26, 33));
    g.fillRoundedRectangle(bounds, 7.0f);
    g.setColour(kStroke);
    g.drawRoundedRectangle(bounds, 7.0f, 1.0f);
    g.setColour(isEnabled() ? kText : kDim.withAlpha(0.6f));
    g.setFont(font(12.0f, true));
    g.drawText(getButtonText(), bounds, juce::Justification::centred);
  }
};

class StepLeds final : public juce::Component {
 public:
  StepLeds() { setInterceptsMouseClicks(false, false); }
  void setState(int step, int bar, bool running) {
    if (step != step_ || bar != bar_ || running != running_) {
      step_ = step;
      bar_ = bar;
      running_ = running;
      repaint();
    }
  }
  void paint(juce::Graphics& g) override {
    auto area = getLocalBounds().toFloat();
    const int count = 16;
    const float width = area.getWidth() / static_cast<float>(count);
    for (int i = 0; i < count; ++i) {
      auto led = juce::Rectangle<float>(area.getX() + width * static_cast<float>(i),
                                        area.getY(), width - 5.0f, area.getHeight())
                     .reduced(0.0f, 4.0f);
      const bool active = running_ && i == step_ % count;
      g.setColour(active ? kVioletSoft
                         : (i % 4 == 0 ? juce::Colour::fromRGB(52, 48, 70)
                                       : juce::Colour::fromRGB(34, 36, 44)));
      g.fillRoundedRectangle(led, 2.5f);
      if (active) {
        g.setColour(kViolet.withAlpha(0.25f));
        g.drawRoundedRectangle(led.expanded(2.0f), 3.5f, 1.5f);
      }
    }
  }

 private:
  int step_ = -1;
  int bar_ = -1;
  bool running_ = false;
};

// ---------------------------------------------------------------------------
// Chronicle / Capture page
// ---------------------------------------------------------------------------

class CapturePanel final : public juce::Component {
 public:
  explicit CapturePanel(AcnaPlaitboxAudioProcessor& processor)
      : processor_(processor) {
    title_.setText("CHRONICLE  /  CAPTURE", juce::dontSendNotification);
    title_.setFont(font(15.0f, true));
    title_.setColour(juce::Label::textColourId, kText);
    addAndMakeVisible(title_);

    status_.setFont(font(10.5f));
    status_.setColour(juce::Label::textColourId, kDim);
    addAndMakeVisible(status_);

    folder_.setFont(font(9.5f));
    folder_.setColour(juce::Label::textColourId, kDim.withAlpha(0.9f));
    folder_.setText(processor_.chronicle().directory(), juce::dontSendNotification);
    addAndMakeVisible(folder_);

    windowBox_.addItemList({"ROLLING 30 S", "ROLLING 1 MIN", "ROLLING 5 MIN",
                            "ROLLING 15 MIN", "ROLLING 30 MIN"}, 1);
    windowBox_.setTextWhenNothingSelected("ROLLING 1 MIN");
    addAndMakeVisible(windowBox_);

    lengthBox_.addItemList({"CAPTURE 15 S", "CAPTURE 30 S", "CAPTURE 1 MIN",
                            "CAPTURE 2 MIN"}, 1);
    lengthBox_.setTextWhenNothingSelected("CAPTURE 30 S");
    addAndMakeVisible(lengthBox_);

    autoCaptureButton_.setButtonText("AUTO MOMENTS");
    autoCaptureButton_.setClickingTogglesState(true);
    addAndMakeVisible(autoCaptureButton_);

    captureButton_.setButtonText("CAPTURE MOMENT");
    captureButton_.onClick = [this] {
      processor_.captureMoment();
      refresh();
    };
    addAndMakeVisible(captureButton_);

    developButton_.setButtonText("DEVELOP BRANCH");
    developButton_.onClick = [this] {
      processor_.developBranch();
      refresh();
    };
    addAndMakeVisible(developButton_);

    recordButton_.setButtonText("RECORD");
    recordButton_.setClickingTogglesState(true);
    recordButton_.onClick = [this] {
      processor_.setContinuousCapture(recordButton_.getToggleState());
      refresh();
    };
    addAndMakeVisible(recordButton_);

    loadButton_.setButtonText("LOAD");
    loadButton_.onClick = [this] {
      const auto* info = selected();
      if (info != nullptr && processor_.loadCapture(*info)) {
        if (onLoaded) {
          onLoaded();
        }
      }
      refresh();
    };
    addAndMakeVisible(loadButton_);

    revealButton_.setButtonText("REVEAL");
    revealButton_.onClick = [this] { processor_.revealCaptureFolder(); };
    addAndMakeVisible(revealButton_);

    deleteButton_.setButtonText("DELETE");
    deleteButton_.onClick = [this] {
      const auto* info = selected();
      if (info != nullptr) {
        processor_.deleteCapture(*info);
      }
      refresh();
    };
    addAndMakeVisible(deleteButton_);

    list_.setModel(&model_);
    list_.setRowHeight(30);
    list_.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list_.setColour(juce::ListBox::outlineColourId, kStroke);
    list_.setOutlineThickness(1);
    addAndMakeVisible(list_);

    auto& apvts = processor_.parameters();
    windowAttachment_ =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            apvts, "captureWindow", windowBox_);
    lengthAttachment_ =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            apvts, "captureLength", lengthBox_);
    autoAttachment_ =
        std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            apvts, "autoCapture", autoCaptureButton_);

    refresh();
  }

  void refresh() {
    model_.items = processor_.captures();
    model_.selected = -1;
    list_.updateContent();

    const bool recording = processor_.continuousCapture();
    recordButton_.setToggleState(recording, juce::dontSendNotification);
    recordButton_.setButtonText(recording ? "STOP RECORDING" : "RECORD");

    status_.setText(
        "ROLLING BUFFER " +
            juce::String(processor_.chronicle().bufferedSeconds(), 1) + " S   Â·   " +
            (recording ? "RECORDING" : "LIVE") + "   Â·   " +
            juce::String(model_.items.size()) + " CAPTURES",
        juce::dontSendNotification);
    status_.setColour(juce::Label::textColourId, recording ? kRed : kDim);
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(kPanelDeep);

    auto bounds = getLocalBounds().reduced(16, 14);
    auto header = bounds.removeFromTop(38);
    g.setColour(kStroke.withAlpha(0.8f));
    g.drawHorizontalLine(header.getBottom() + 6, static_cast<float>(bounds.getX()),
                         static_cast<float>(bounds.getRight()));

    // List header row.
    auto listArea = list_.getBounds();
    g.setColour(kDim.withAlpha(0.9f));
    g.setFont(font(9.0f, true));
    g.drawText("CAPTURE", listArea.getX() + 10, listArea.getY() - 18,
               listArea.getWidth() / 2, 14, juce::Justification::centredLeft);
    g.drawText("KIND", listArea.getX() + listArea.getWidth() * 48 / 100,
               listArea.getY() - 18, 70, 14, juce::Justification::centredLeft);
    g.drawText("LENGTH", listArea.getX() + listArea.getWidth() * 64 / 100,
               listArea.getY() - 18, 70, 14, juce::Justification::centredLeft);
    g.drawText("BAR / TIME", listArea.getX() + listArea.getWidth() * 78 / 100,
               listArea.getY() - 18, 120, 14, juce::Justification::centredLeft);
  }

  void resized() override {
    auto bounds = getLocalBounds().reduced(16, 14);
    auto header = bounds.removeFromTop(38);
    auto titleArea = header.removeFromLeft(320);
    title_.setBounds(titleArea.removeFromTop(20));
    status_.setBounds(titleArea.removeFromTop(16));

    bounds.removeFromTop(14);
    auto left = bounds.removeFromLeft(330);
    auto right = bounds;

    windowBox_.setBounds(left.removeFromTop(28));
    left.removeFromTop(6);
    lengthBox_.setBounds(left.removeFromTop(28));
    left.removeFromTop(6);
    autoCaptureButton_.setBounds(left.removeFromTop(26));
    left.removeFromTop(12);
    auto row = left.removeFromTop(34);
    captureButton_.setBounds(row.removeFromLeft(150));
    row.removeFromLeft(8);
    developButton_.setBounds(row);
    left.removeFromTop(8);
    recordButton_.setBounds(left.removeFromTop(34));
    left.removeFromTop(12);
    folder_.setBounds(left.removeFromBottom(40));

    list_.setBounds(right.reduced(6, 18));
    auto actions = right.removeFromBottom(0);
    juce::ignoreUnused(actions);

    auto buttonRow = getLocalBounds().reduced(16, 14).removeFromBottom(30);
    buttonRow.removeFromLeft(330);
    loadButton_.setBounds(buttonRow.removeFromLeft(80));
    buttonRow.removeFromLeft(6);
    revealButton_.setBounds(buttonRow.removeFromLeft(90));
    buttonRow.removeFromLeft(6);
    deleteButton_.setBounds(buttonRow.removeFromLeft(80));
  }

 private:
  struct Model final : public juce::ListBoxModel {
    std::vector<acna::CaptureInfo> items;
    int selected = -1;
    std::function<void(int)> onSelection;

    int getNumRows() override { return static_cast<int>(items.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height,
                          bool isSelected) override {
      if (row < 0 || row >= static_cast<int>(items.size())) {
        return;
      }
      const auto& info = items[static_cast<size_t>(row)];
      if (isSelected) {
        g.setColour(kViolet.withAlpha(0.20f));
        g.fillRect(0, 0, width, height);
      } else if (row % 2 == 1) {
        g.setColour(juce::Colours::white.withAlpha(0.015f));
        g.fillRect(0, 0, width, height);
      }

      g.setColour(kText);
      g.setFont(font(11.0f, true));
      g.drawText(juce::String(info.name), 10, 0, width * 45 / 100, height,
                 juce::Justification::centredLeft);

      g.setColour(kVioletSoft);
      g.setFont(font(9.5f, true));
      g.drawText(juce::String(info.kind).toUpperCase(), width * 48 / 100, 0, 80,
                 height, juce::Justification::centredLeft);

      g.setColour(kDim);
      g.setFont(font(10.0f));
      g.drawText(juce::String(info.seconds, 1) + " s", width * 64 / 100, 0, 80,
                 height, juce::Justification::centredLeft);
      g.drawText("bar " + juce::String(info.bar) + "   " +
                     juce::Time(info.createdUnix * 1000).formatted("%H:%M"),
                 width * 78 / 100, 0, width * 20 / 100, height,
                 juce::Justification::centredLeft);
    }

    void selectedRowsChanged(int row) override {
      selected = row;
      if (onSelection) {
        onSelection(row);
      }
    }
  };

  const acna::CaptureInfo* selected() const {
    if (model_.selected < 0 ||
        model_.selected >= static_cast<int>(model_.items.size())) {
      return nullptr;
    }
    return &model_.items[static_cast<size_t>(model_.selected)];
  }

  AcnaPlaitboxAudioProcessor& processor_;
  juce::Label title_, status_, folder_;
  juce::ComboBox windowBox_, lengthBox_;
  juce::TextButton autoCaptureButton_, captureButton_, developButton_, recordButton_;
  juce::TextButton loadButton_, revealButton_, deleteButton_;
  juce::ListBox list_;
  Model model_;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
      windowAttachment_, lengthAttachment_;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
      autoAttachment_;

 public:
  std::function<void()> onLoaded;
};

// ---------------------------------------------------------------------------
// Compose / export page
// ---------------------------------------------------------------------------

class ComposePanel final : public juce::Component {
 public:
  explicit ComposePanel(AcnaPlaitboxAudioProcessor& processor)
      : processor_(processor) {
    title_.setText("COMPOSE  /  EXPORT", juce::dontSendNotification);
    title_.setFont(font(15.0f, true));
    title_.setColour(juce::Label::textColourId, kText);
    addAndMakeVisible(title_);

    status_.setFont(font(10.5f));
    status_.setColour(juce::Label::textColourId, kDim);
    addAndMakeVisible(status_);

    barsBox_.addItemList({"8 BARS", "16 BARS", "32 BARS", "64 BARS", "128 BARS"}, 1);
    barsBox_.setSelectedId(3, juce::dontSendNotification);
    addAndMakeVisible(barsBox_);

    variationsBox_.addItemList({"1 VARIATION", "2 VARIATIONS", "4 VARIATIONS"}, 1);
    variationsBox_.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(variationsBox_);

    formatBox_.addItemList({"WAV 32-BIT FLOAT", "WAV 16-BIT", "AIFF 16-BIT"}, 1);
    formatBox_.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(formatBox_);

    stemsButton_.setButtonText("STEMS");
    stemsButton_.setClickingTogglesState(true);
    stemsButton_.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(stemsButton_);

    midiButton_.setButtonText("MIDI");
    midiButton_.setClickingTogglesState(true);
    midiButton_.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(midiButton_);

    loopsButton_.setButtonText("LOOP");
    loopsButton_.setClickingTogglesState(true);
    loopsButton_.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(loopsButton_);

    renderButton_.setButtonText("RENDER COMPOSITION");
    renderButton_.onClick = [this] { startRender(); };
    addAndMakeVisible(renderButton_);

    openFolderButton_.setButtonText("OPEN EXPORTS FOLDER");
    openFolderButton_.onClick = [this] { processor_.revealExportsFolder(); };
    addAndMakeVisible(openFolderButton_);

    saveProjectButton_.onClick = [this] {
      chooser_ = std::make_unique<juce::FileChooser>(
          "Save ACNA project",
          acna::userpaths::presets("PLAITBOX").getChildFile("Session.acnap"),
          "*.acnap");
      chooser_->launchAsync(
          juce::FileBrowserComponent::saveMode |
              juce::FileBrowserComponent::canSelectFiles |
              juce::FileBrowserComponent::warnAboutOverwriting,
          [this](const juce::FileChooser& chooser) {
            const auto result = chooser.getResult();
            if (result != juce::File()) {
              processor_.saveProject(result.getFullPathName().toStdString());
            }
          });
    };
    addAndMakeVisible(saveProjectButton_);

    loadProjectButton_.onClick = [this] {
      chooser_ = std::make_unique<juce::FileChooser>(
          "Load ACNA project",
          acna::userpaths::presets("PLAITBOX"),
          "*.acnap");
      chooser_->launchAsync(
          juce::FileBrowserComponent::openMode |
              juce::FileBrowserComponent::canSelectFiles,
          [this](const juce::FileChooser& chooser) {
            const auto result = chooser.getResult();
            if (result != juce::File()) {
              processor_.loadProject(result.getFullPathName().toStdString());
            }
          });
    };
    addAndMakeVisible(loadProjectButton_);

    list_.setModel(&model_);
    list_.setRowHeight(28);
    list_.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list_.setOutlineThickness(1);
    list_.setColour(juce::ListBox::outlineColourId, kStroke);
    addAndMakeVisible(list_);

    refresh();
  }

  void refresh() {
    const auto state = processor_.exportState();

    if (state.running) {
      status_.setText("RENDERING  " + juce::String(state.progress * 100.0f, 0) + "%",
                      juce::dontSendNotification);
      status_.setColour(juce::Label::textColourId, kVioletSoft);
      renderButton_.setButtonText("CANCEL");
      renderButton_.onClick = [this] { processor_.cancelExport(); };
    } else {
      renderButton_.setButtonText("RENDER COMPOSITION");
      renderButton_.onClick = [this] { startRender(); };

      if (state.finished && state.ok) {
        status_.setText("DONE   |   " + juce::String(state.seconds, 1) + " S   |   " +
                            juce::String(state.midiNotes) + " NOTES",
                        juce::dontSendNotification);
        status_.setColour(juce::Label::textColourId, kGreen);
      } else if (state.finished && !state.ok) {
        status_.setText(state.cancelled ? "CANCELLED"
                                        : ("FAILED: " + juce::String(state.error)),
                        juce::dontSendNotification);
        status_.setColour(juce::Label::textColourId, kRed);
      } else {
        status_.setText("READY", juce::dontSendNotification);
        status_.setColour(juce::Label::textColourId, kDim);
      }
    }

    if (!state.running) {
      model_.folders = processor_.exportFolders();
      list_.updateContent();
    }
    repaint();
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(kPanelDeep);

    auto bounds = getLocalBounds().reduced(16, 14);
    auto header = bounds.removeFromTop(38);
    g.setColour(kStroke.withAlpha(0.8f));
    g.drawHorizontalLine(header.getBottom() + 6, static_cast<float>(bounds.getX()),
                         static_cast<float>(bounds.getRight()));

    // Progress bar.
    const auto state = processor_.exportState();
    if (state.running) {
      auto bar = juce::Rectangle<int>(bounds.getX(), barsBox_.getBounds().getBottom() + 130,
                                      bounds.getWidth() / 2 - 40, 6);
      g.setColour(juce::Colour::fromRGB(34, 36, 44));
      g.fillRoundedRectangle(bar.toFloat(), 3.0f);
      g.setColour(kViolet);
      g.fillRoundedRectangle(
          bar.toFloat().withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, state.progress)),
          3.0f);
    }

    // Section timeline of the last render.
    auto timeline = timelineBounds_;
    if (!timeline.isEmpty() && !state.sections.empty()) {
      g.setColour(kDim);
      g.setFont(font(9.0f, true));
      g.drawText("LAST RENDER  /  SECTION TIMELINE", timeline.removeFromTop(14),
                 juce::Justification::centredLeft);

      auto strip = timeline.removeFromTop(28).toFloat();
      g.setColour(juce::Colour::fromRGB(30, 32, 40));
      g.fillRoundedRectangle(strip, 4.0f);

      static const juce::Colour colours[] = {
          juce::Colour::fromRGB(120, 90, 200), juce::Colour::fromRGB(139, 92, 246),
          juce::Colour::fromRGB(190, 120, 246), juce::Colour::fromRGB(70, 120, 200),
          juce::Colour::fromRGB(90, 180, 200)};
      int totalBars = 0;
      for (const auto& section : state.sections) {
        totalBars += std::max(1, section.bars);
      }
      float x = strip.getX();
      int colourIndex = 0;
      for (const auto& section : state.sections) {
        const float width =
            strip.getWidth() * static_cast<float>(std::max(1, section.bars)) /
            static_cast<float>(std::max(1, totalBars));
        juce::Rectangle<float> block(x, strip.getY(), width - 3.0f, strip.getHeight());
        g.setColour(colours[colourIndex % 5].withAlpha(0.75f));
        g.fillRoundedRectangle(block, 4.0f);
        if (width > 60.0f) {
          g.setColour(juce::Colours::white.withAlpha(0.85f));
          g.setFont(font(9.0f, true));
          g.drawText(section.name, block.toNearestInt(), juce::Justification::centred);
        }
        x += width;
        ++colourIndex;
      }
    }
  }

  void resized() override {
    auto bounds = getLocalBounds().reduced(16, 14);
    auto header = bounds.removeFromTop(38);
    auto titleArea = header.removeFromLeft(320);
    title_.setBounds(titleArea.removeFromTop(20));
    status_.setBounds(titleArea.removeFromTop(16));

    bounds.removeFromTop(14);
    auto left = bounds.removeFromLeft(340);
    auto right = bounds;

    barsBox_.setBounds(left.removeFromTop(28));
    left.removeFromTop(6);
    variationsBox_.setBounds(left.removeFromTop(28));
    left.removeFromTop(6);
    formatBox_.setBounds(left.removeFromTop(28));
    left.removeFromTop(10);
    auto options = left.removeFromTop(26);
    stemsButton_.setBounds(options.removeFromLeft(80));
    options.removeFromLeft(6);
    midiButton_.setBounds(options.removeFromLeft(70));
    options.removeFromLeft(6);
    loopsButton_.setBounds(options.removeFromLeft(70));
    left.removeFromTop(12);
    renderButton_.setBounds(left.removeFromTop(36));
    left.removeFromTop(8);
    openFolderButton_.setBounds(left.removeFromTop(30));
    left.removeFromTop(8);
    saveProjectButton_.setBounds(left.removeFromTop(30));
    left.removeFromTop(6);
    loadProjectButton_.setBounds(left.removeFromTop(30));

    timelineBounds_ = right.removeFromBottom(60).reduced(0, 4);
    list_.setBounds(right.reduced(0, 18));
  }

 private:
  struct Model final : public juce::ListBoxModel {
    std::vector<std::string> folders;

    int getNumRows() override { return static_cast<int>(folders.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height,
                          bool selected) override {
      if (row < 0 || row >= static_cast<int>(folders.size())) {
        return;
      }
      if (selected) {
        g.setColour(kViolet.withAlpha(0.20f));
        g.fillRect(0, 0, width, height);
      }
      g.setColour(kText);
      g.setFont(font(11.0f));
      g.drawText(juce::String(folders[static_cast<size_t>(row)]), 10, 0,
                 width - 20, height, juce::Justification::centredLeft);
    }
  };

  void startRender() {
    const int bars = [this] {
      switch (barsBox_.getSelectedId()) {
        case 1: return 8;
        case 2: return 16;
        case 3: return 32;
        case 4: return 64;
        case 5: return 128;
        default: return 32;
      }
    }();
    const int variations = variationsBox_.getSelectedId() == 1
                               ? 1
                               : (variationsBox_.getSelectedId() == 2 ? 2 : 4);
    processor_.startExport(bars, stemsButton_.getToggleState(),
                           midiButton_.getToggleState(),
                           loopsButton_.getToggleState(),
                           juce::jlimit(0, 2, formatBox_.getSelectedId() - 1),
                           variations);
    refresh();
  }

  AcnaPlaitboxAudioProcessor& processor_;
  juce::Label title_, status_;
  juce::ComboBox barsBox_, variationsBox_, formatBox_;
  juce::TextButton stemsButton_, midiButton_, loopsButton_;
  juce::TextButton renderButton_, openFolderButton_;
  juce::TextButton saveProjectButton_{"SAVE PROJECT"}, loadProjectButton_{"LOAD PROJECT"};
  std::unique_ptr<juce::FileChooser> chooser_;
  juce::ListBox list_;
  Model model_;
  juce::Rectangle<int> timelineBounds_;
};

// ---------------------------------------------------------------------------
// Arrange page (M6)
// ---------------------------------------------------------------------------

class ArrangePanel final : public juce::Component {
 public:
  explicit ArrangePanel(AcnaPlaitboxAudioProcessor& processor)
      : processor_(processor) {
    scenes_ = processor_.arrangement();
    enabled_ = processor_.arrangementEnabled();
    loop_ = processor_.arrangementLoop();
    if (scenes_.empty()) {
      scenes_ = {{1, 16}, {2, 8}, {3, 8}};
      push();
    }

    title_.setText("ARRANGE  /  SCENES", juce::dontSendNotification);
    title_.setFont(font(15.0f, true));
    title_.setColour(juce::Label::textColourId, kText);
    addAndMakeVisible(title_);

    status_.setFont(font(10.5f));
    status_.setColour(juce::Label::textColourId, kDim);
    addAndMakeVisible(status_);

    enabledButton_.setButtonText("USE ARRANGEMENT");
    enabledButton_.setClickingTogglesState(true);
    enabledButton_.setToggleState(enabled_, juce::dontSendNotification);
    enabledButton_.onClick = [this] {
      enabled_ = enabledButton_.getToggleState();
      push();
    };
    addAndMakeVisible(enabledButton_);

    loopButton_.setButtonText("LOOP");
    loopButton_.setClickingTogglesState(true);
    loopButton_.setToggleState(loop_, juce::dontSendNotification);
    loopButton_.onClick = [this] {
      loop_ = loopButton_.getToggleState();
      push();
    };
    addAndMakeVisible(loopButton_);

    addButton_.setButtonText("ADD SCENE");
    addButton_.onClick = [this] {
      if (static_cast<int>(scenes_.size()) < kMaxRows) {
        scenes_.push_back({1, 8});
        push();
        rebuild();
      }
    };
    addAndMakeVisible(addButton_);

    for (int i = 0; i < kMaxRows; ++i) {
      Row& row = rows_[i];
      row.section.addItemList({"EMERGENCE", "DEVELOPMENT", "CLIMAX", "DRIFT",
                               "RETURN"}, 1);
      row.section.onChange = [this, i] {
        if (rebuilding_ || i >= static_cast<int>(scenes_.size())) {
          return;
        }
        scenes_[static_cast<size_t>(i)].section =
            juce::jmax(0, rows_[i].section.getSelectedId() - 1);
        push();
      };
      addAndMakeVisible(row.section);

      row.bars.addItemList({"4 BARS", "8 BARS", "16 BARS", "32 BARS"}, 1);
      row.bars.onChange = [this, i] {
        if (rebuilding_ || i >= static_cast<int>(scenes_.size())) {
          return;
        }
        static const int values[] = {4, 8, 16, 32};
        const int id = juce::jlimit(1, 4, rows_[i].bars.getSelectedId());
        scenes_[static_cast<size_t>(i)].bars = values[id - 1];
        push();
      };
      addAndMakeVisible(row.bars);

      row.remove.setButtonText("X");
      row.remove.onClick = [this, i] {
        if (i < static_cast<int>(scenes_.size())) {
          scenes_.erase(scenes_.begin() + i);
          push();
          rebuild();
        }
      };
      addAndMakeVisible(row.remove);
    }

    rebuild();
  }

  void refresh() {
    const auto state = processor_.exportState();
    juce::ignoreUnused(state);
    const int total = totalBars();
    const double seconds =
        total * 240.0 / std::max(20.0, processor_.generator().tempo());
    int sceneIndex = 0;
    {
      std::lock_guard<std::mutex> lock(refreshMutex_);
      sceneIndex = processor_.generator().sceneIndex();
    }
    status_.setText(
        juce::String(scenes_.size()) + " SCENES   |   " + juce::String(total) +
            " BARS   |   " + juce::String(seconds, 0) + " S   |   " +
            (enabled_ ? "ACTIVE" : "AUTONOMOUS") +
            (enabled_ ? ("   |   SCENE " + juce::String(sceneIndex + 1)) : ""),
        juce::dontSendNotification);
    status_.setColour(juce::Label::textColourId,
                      enabled_ ? kVioletSoft : kDim);
    repaint();
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(kPanelDeep);

    auto bounds = getLocalBounds().reduced(16, 14);
    auto header = bounds.removeFromTop(38);
    g.setColour(kStroke.withAlpha(0.8f));
    g.drawHorizontalLine(header.getBottom() + 6, static_cast<float>(bounds.getX()),
                         static_cast<float>(bounds.getRight()));

    // Timeline preview.
    auto timeline = timelineBounds_;
    if (!timeline.isEmpty() && !scenes_.empty()) {
      g.setColour(kDim);
      g.setFont(font(9.0f, true));
      g.drawText("SCENE TIMELINE", timeline.removeFromTop(14),
                 juce::Justification::centredLeft);
      auto strip = timeline.removeFromTop(30).toFloat();
      g.setColour(juce::Colour::fromRGB(30, 32, 40));
      g.fillRoundedRectangle(strip, 4.0f);

      static const juce::Colour colours[] = {
          juce::Colour::fromRGB(120, 90, 200), juce::Colour::fromRGB(139, 92, 246),
          juce::Colour::fromRGB(190, 120, 246), juce::Colour::fromRGB(70, 120, 200),
          juce::Colour::fromRGB(90, 180, 200)};
      const int total = juce::jmax(1, totalBars());
      float x = strip.getX();
      for (size_t i = 0; i < scenes_.size(); ++i) {
        const float width = strip.getWidth() *
                            static_cast<float>(scenes_[i].bars) /
                            static_cast<float>(total);
        juce::Rectangle<float> block(x, strip.getY(), width - 3.0f,
                                     strip.getHeight());
        const int section = juce::jlimit(0, 4, scenes_[i].section);
        g.setColour(colours[section].withAlpha(0.8f));
        g.fillRoundedRectangle(block, 4.0f);
        if (width > 70.0f) {
          const char* names[] = {"EMERGENCE", "DEVELOPMENT", "CLIMAX", "DRIFT",
                                 "RETURN"};
          g.setColour(juce::Colours::white.withAlpha(0.9f));
          g.setFont(font(9.0f, true));
          g.drawText(names[section], block.toNearestInt(),
                     juce::Justification::centred);
        }
        x += width;
      }

      // Current scene marker.
      if (enabled_) {
        const int index = processor_.generator().sceneIndex();
        if (index >= 0 && index < static_cast<int>(scenes_.size())) {
          float markerX = strip.getX();
          for (int i = 0; i < index; ++i) {
            markerX += strip.getWidth() * static_cast<float>(scenes_[static_cast<size_t>(i)].bars) /
                       static_cast<float>(total);
          }
          g.setColour(kText);
          g.fillRect(markerX, strip.getY() - 3.0f, 2.0f, strip.getHeight() + 6.0f);
        }
      }
    }
  }

  void resized() override {
    auto bounds = getLocalBounds().reduced(16, 14);
    auto header = bounds.removeFromTop(38);
    auto titleArea = header.removeFromLeft(320);
    title_.setBounds(titleArea.removeFromTop(20));
    status_.setBounds(titleArea.removeFromTop(16));

    bounds.removeFromTop(14);
    auto left = bounds.removeFromLeft(300);
    auto right = bounds;

    enabledButton_.setBounds(left.removeFromTop(28));
    left.removeFromTop(6);
    auto toggleRow = left.removeFromTop(26);
    loopButton_.setBounds(toggleRow.removeFromLeft(90));
    toggleRow.removeFromLeft(8);
    addButton_.setBounds(toggleRow.removeFromLeft(110));
    left.removeFromTop(10);

    for (int i = 0; i < kMaxRows; ++i) {
      auto row = left.removeFromTop(32);
      if (row.getBottom() > left.getBottom()) {
        break;
      }
      rows_[i].section.setBounds(row.removeFromLeft(120));
      row.removeFromLeft(6);
      rows_[i].bars.setBounds(row.removeFromLeft(90));
      row.removeFromLeft(6);
      rows_[i].remove.setBounds(row.removeFromLeft(28));
    }

    timelineBounds_ = right.removeFromTop(60).reduced(0, 4);
  }

 private:
  static constexpr int kMaxRows = 8;

  struct Row {
    juce::ComboBox section;
    juce::ComboBox bars;
    juce::TextButton remove;
  };

  int totalBars() const {
    int total = 0;
    for (const auto& scene : scenes_) {
      total += juce::jmax(1, scene.bars);
    }
    return juce::jmax(1, total);
  }

  void push() {
    processor_.setArrangement(scenes_, enabled_, loop_);
    refresh();
  }

  void rebuild() {
    rebuilding_ = true;
    for (int i = 0; i < kMaxRows; ++i) {
      Row& row = rows_[i];
      const bool used = i < static_cast<int>(scenes_.size());
      row.section.setVisible(used);
      row.bars.setVisible(used);
      row.remove.setVisible(used);
      if (used) {
        row.section.setSelectedId(scenes_[static_cast<size_t>(i)].section + 1,
                                  juce::dontSendNotification);
        const int bars = scenes_[static_cast<size_t>(i)].bars;
        const int id = bars <= 4 ? 1 : (bars <= 8 ? 2 : (bars <= 16 ? 3 : 4));
        row.bars.setSelectedId(id, juce::dontSendNotification);
      }
    }
    rebuilding_ = false;
    refresh();
  }

  AcnaPlaitboxAudioProcessor& processor_;
  juce::Label title_, status_;
  juce::TextButton enabledButton_, loopButton_, addButton_;
  Row rows_[kMaxRows];
  std::vector<acna::GenerativeEngine::Scene> scenes_;
  bool enabled_ = false;
  bool loop_ = true;
  bool rebuilding_ = false;
  mutable std::mutex refreshMutex_;
  juce::Rectangle<int> timelineBounds_;
};

}  // namespace

// ===========================================================================
// Editor implementation
// ===========================================================================

struct AcnaPlaitboxAudioProcessorEditor::Impl {
  Impl(AcnaPlaitboxAudioProcessor& p) : processor(p) {
    lookAndFeel = std::make_unique<PlaitboxLookAndFeel>();

    logoTitle.setImage(acna::brand::makeMarkImage(24, kText, kVioletSoft));
    logoTitle.setImagePlacement(juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yBottom
                                | juce::RectanglePlacement::doNotResize);
    logoSub.setText("PLAITBOX", juce::dontSendNotification);
    logoSub.setFont(font(20.0f, true));
    logoSub.setColour(juce::Label::textColourId, kVioletSoft);
    logoSub.setJustificationType(juce::Justification::topLeft);
    for (auto* c : { (juce::Component*) &logoTitle, (juce::Component*) &logoSub }) {
      c->setInterceptsMouseClicks(false, false);
    }

    const juce::StringArray tabNames{"Generate", "Capture", "Compose", "Arrange",
                                     "Mix", "Export"};
    for (int i = 0; i < tabNames.size(); ++i) {
      auto* tab = new TabButton(tabNames[i]);
      tab->onClick = [this, i] { setTab(i); };
      tabs.add(tab);
    }

    voicesValue.setText("16", juce::dontSendNotification);
    generationValue.setText("Autonomous", juce::dontSendNotification);
    compositionValue.setText("Hybrid", juce::dontSendNotification);
    exportValue.setText("Everything", juce::dontSendNotification);
    for (auto* label : {&voicesValue, &generationValue, &compositionValue,
                        &exportValue}) {
      label->setFont(font(12.0f));
      label->setColour(juce::Label::textColourId, kText);
      label->setJustificationType(juce::Justification::centredRight);
    }

    keyBox.addItemList({"A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G",
                        "G#"}, 1);
    scaleBox.addItemList(
        [] {
          juce::StringArray names;
          for (int i = 0; i < 10; ++i) {
            names.add(acna::scaleName(static_cast<acna::ScaleId>(i)));
          }
          return names;
        }(),
        1);

    struct SliderSpec {
      const char* id;
      const char* name;
    };
    const SliderSpec specs[] = {{"density", "Density"},
                                {"energy", "Energy"},
                                {"complexity", "Complexity"},
                                {"evolution", "Evolution"},
                                {"stability", "Stability"},
                                {"harmonicDrift", "Harmonic Drift"},
                                {"swing", "Swing"},
                                {"structure", "Structure"},
                                {"memory", "Memory"},
                                {"arc", "Arc (min)"}};
    for (const auto& spec : specs) {
      auto* slider = new juce::Slider(juce::Slider::LinearBar, juce::Slider::NoTextBox);
      slider->setName(spec.name);
      slider->setRange(0.0, 100.0, 0.1);
      slider->setColour(juce::Slider::trackColourId, kViolet.withAlpha(0.75f));
      slider->setNumDecimalPlacesToDisplay(0);
      slider->setLookAndFeel(lookAndFeel.get());
      intentSliders.add(slider);
      intentAttachments.push_back(
          std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
              processor.parameters(), spec.id, *slider));
    }

    visualizer = std::make_unique<Visualizer>(processor);
    stepLeds = std::make_unique<StepLeds>();

    playButton = std::make_unique<IconButton>("PLAY");
    playButton->onClick = [this] { processor.toggleTransport(); };

    generatePower = std::make_unique<PowerButton>();
    generatePower->onClick = [this] {
      if (auto* param = processor.parameters().getParameter("generate")) {
        param->setValueNotifyingHost(generatePower->getToggleState() ? 1.0f : 0.0f);
      }
    };
    generatePower->setToggleState(true, juce::dontSendNotification);

    regenerateButton = std::make_unique<IconButton>("SEED");
    regenerateButton->onClick = [this] {
      processor.generator().regenerate();
      refreshInspector();
    };

    randomiseButton = std::make_unique<IconButton>("RANDOM");
    randomiseButton->onClick = [this] {
      processor.randomiseAll();
      refreshInspector();
      refreshStripSelection();
    };

    for (int i = 0; i < acna::kMaxVoices; ++i) {
      auto* strip = new VoiceStrip(processor, i, [this](int index) {
        selectedVoice = index;
        refreshStripSelection();
        refreshInspector();
      });
      strips.add(strip);
    }

    master_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    master_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    master_.setColour(juce::Slider::rotarySliderFillColourId, kCyan);
    masterLabel.setText("MASTER", juce::dontSendNotification);
    masterLabel.setFont(font(9.0f, true));
    masterLabel.setColour(juce::Label::textColourId, kDim);
    masterLabel.setJustificationType(juce::Justification::centred);

    for (int m = 0; m < acna::kModelCount; ++m) {
      modelBox.addItem(juce::String(m + 1).paddedLeft('0', 2) + "  " +
                           acna::modelInfo(m).name,
                       m + 1);
    }
    modelBox.onChange = [this] {
      acna::VoiceConfig config = processor.voiceConfig(selectedVoice);
      config.model = modelBox.getSelectedId() - 1;
      processor.setVoiceConfig(selectedVoice, config);
    };

    for (int r = 0; r < 8; ++r) {
      roleBox.addItem(voiceRoleLabel(static_cast<acna::VoiceRole>(r)), r + 1);
    }
    roleBox.onChange = [this] {
      acna::VoiceConfig config = processor.voiceConfig(selectedVoice);
      config.role = static_cast<acna::VoiceRole>(roleBox.getSelectedId() - 1);
      processor.setVoiceConfig(selectedVoice, config);
    };

    auto addParamSlider = [this](const juce::String& name) {
      auto* slider = new juce::Slider(juce::Slider::LinearBar, juce::Slider::NoTextBox);
      slider->setName(name);
      slider->setRange(0.0, 1.0, 0.001);
      slider->setNumDecimalPlacesToDisplay(2);
      slider->setColour(juce::Slider::trackColourId, kViolet.withAlpha(0.6f));
      inspectorSliders.add(slider);
      return slider;
    };
    harmonics_ = addParamSlider("Harmonics");
    timbre_ = addParamSlider("Timbre");
    morph_ = addParamSlider("Morph");
    decay_ = addParamSlider("Decay");
    lpg_ = addParamSlider("Colour");

    auto bind = [this](juce::Slider* slider, float acna::VoiceConfig::*member) {
      slider->onValueChange = [this, slider, member] {
        acna::VoiceConfig config = processor.voiceConfig(selectedVoice);
        config.*member = static_cast<float>(slider->getValue());
        processor.setVoiceConfig(selectedVoice, config);
      };
    };
    bind(harmonics_, &acna::VoiceConfig::harmonics);
    bind(timbre_, &acna::VoiceConfig::timbre);
    bind(morph_, &acna::VoiceConfig::morph);
    bind(decay_, &acna::VoiceConfig::decay);
    bind(lpg_, &acna::VoiceConfig::lpgColour);

    pan_.setSliderStyle(juce::Slider::LinearBar);
    pan_.setName("Pan");
    pan_.setRange(-1.0, 1.0, 0.01);
    pan_.setColour(juce::Slider::trackColourId, juce::Colour::fromRGB(70, 80, 100));
    pan_.onValueChange = [this] {
      acna::VoiceConfig config = processor.voiceConfig(selectedVoice);
      config.pan = static_cast<float>(pan_.getValue());
      processor.setVoiceConfig(selectedVoice, config);
    };

    muteButton.setButtonText("MUTE");
    muteButton.setClickingTogglesState(true);
    muteButton.onClick = [this] {
      processor.setVoiceMute(selectedVoice, muteButton.getToggleState());
    };
    soloButton.setButtonText("SOLO");
    soloButton.setClickingTogglesState(true);
    soloButton.onClick = [this] {
      processor.setVoiceSolo(selectedVoice, soloButton.getToggleState());
    };
    droneButton.setButtonText("DRONE");
    droneButton.setClickingTogglesState(true);
    droneButton.onClick = [this] {
      acna::VoiceConfig config = processor.voiceConfig(selectedVoice);
      config.gateMode = droneButton.getToggleState() ? acna::GateMode::Sustained
                                                     : acna::GateMode::Enveloped;
      processor.setVoiceConfig(selectedVoice, config);
    };

    randomiseVoiceButton.setButtonText("RANDOMISE VOICE");
    randomiseVoiceButton.onClick = [this] {
      processor.randomiseVoice(selectedVoice, 1.0f);
      refreshInspector();
    };

    auto& apvts = processor.parameters();
    masterAttachment =
        std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            apvts, "masterGain", master_);
    keyAttachment =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            apvts, "root", keyBox);
    scaleAttachment =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            apvts, "scale", scaleBox);
    midiModeBox.addItemList({"ROUND ROBIN", "VOICE PER CHANNEL"}, 1);
    midiAttachment =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            apvts, "midiMode", midiModeBox);

    refreshInspector();

    capturePanel = std::make_unique<CapturePanel>(processor);
    capturePanel->onLoaded = [this] { setTab(0); };

    composePanel = std::make_unique<ComposePanel>(processor);
    arrangePanel = std::make_unique<ArrangePanel>(processor);
  }

  void setTab(int index) {
    activeTab = juce::jlimit(0, tabs.size() - 1, index);
    for (int i = 0; i < tabs.size(); ++i) {
      tabs[i]->setActive(i == activeTab);
    }
    if (capturePanel) {
      capturePanel->setVisible(activeTab == 1);
      if (activeTab == 1) {
        capturePanel->refresh();
        capturePanel->toFront(false);
      }
    }
    if (composePanel) {
      composePanel->setVisible(activeTab == 2);
      if (activeTab == 2) {
        composePanel->refresh();
        composePanel->toFront(false);
      }
    }
    if (arrangePanel) {
      arrangePanel->setVisible(activeTab == 3);
      if (activeTab == 3) {
        arrangePanel->refresh();
        arrangePanel->toFront(false);
      }
    }
    if (onTabChanged) {
      onTabChanged();
    }
    repaintAll();
  }

  void refreshStripSelection() {
    for (int i = 0; i < strips.size(); ++i) {
      strips[i]->setSelected(i == selectedVoice);
    }
  }

  void refreshInspector() {
    const acna::VoiceConfig config = processor.voiceConfig(selectedVoice);
    modelBox.setSelectedId(config.model + 1, juce::dontSendNotification);
    roleBox.setSelectedId(static_cast<int>(config.role) + 1,
                          juce::dontSendNotification);
    harmonics_->setValue(config.harmonics, juce::dontSendNotification);
    timbre_->setValue(config.timbre, juce::dontSendNotification);
    morph_->setValue(config.morph, juce::dontSendNotification);
    decay_->setValue(config.decay, juce::dontSendNotification);
    lpg_->setValue(config.lpgColour, juce::dontSendNotification);
    pan_.setValue(config.pan, juce::dontSendNotification);
    muteButton.setToggleState(processor.voiceMute(selectedVoice),
                              juce::dontSendNotification);
    soloButton.setToggleState(processor.voiceSolo(selectedVoice),
                              juce::dontSendNotification);
    droneButton.setToggleState(config.gateMode == acna::GateMode::Sustained,
                               juce::dontSendNotification);
  }

  void repaintAll() {
    if (onRepaint) {
      onRepaint();
    }
  }

  void layout(juce::Rectangle<int> bounds) {
    auto area = bounds;
    auto header = area.removeFromTop(64);
    auto console = area.removeFromBottom(200);
    auto left = area.removeFromLeft(258);
    auto right = area.removeFromRight(252);
    auto centre = area.reduced(12, 10);

    if (capturePanel) {
      capturePanel->setBounds(juce::Rectangle<int>(
          0, header.getBottom(), bounds.getWidth(),
          console.getY() - header.getBottom()));
    }
    if (composePanel) {
      composePanel->setBounds(juce::Rectangle<int>(
          0, header.getBottom(), bounds.getWidth(),
          console.getY() - header.getBottom()));
    }
    if (arrangePanel) {
      arrangePanel->setBounds(juce::Rectangle<int>(
          0, header.getBottom(), bounds.getWidth(),
          console.getY() - header.getBottom()));
    }

    // ---- header ---------------------------------------------------------
    auto headerArea = header.reduced(18, 0);
    auto logo = headerArea.removeFromLeft(210);
    logoTitle.setBounds(logo.removeFromTop(30).translated(0, 10));
    logoSub.setBounds(logo.removeFromTop(20).translated(0, 12));

    auto icons = headerArea.removeFromRight(96);
    icons.removeFromTop(18);
    headerArea.removeFromRight(12);
    const int tabWidth = headerArea.getWidth() / juce::jmax(1, tabs.size());
    for (auto* tab : tabs) {
      tab->setBounds(headerArea.removeFromLeft(tabWidth).reduced(3, 0));
    }

    // ---- left column ----------------------------------------------------
    auto leftArea = left.reduced(16, 14);
    labelBounds[0] = leftArea.removeFromTop(14);
    leftArea.removeFromTop(4);
    voicesValue.setBounds(leftArea.removeFromTop(26));
    leftArea.removeFromTop(10);

    labelBounds[1] = leftArea.removeFromTop(14);
    leftArea.removeFromTop(4);
    generationValue.setBounds(leftArea.removeFromTop(26));
    leftArea.removeFromTop(10);

    labelBounds[2] = leftArea.removeFromTop(14);
    leftArea.removeFromTop(4);
    compositionValue.setBounds(leftArea.removeFromTop(26));
    leftArea.removeFromTop(10);

    labelBounds[3] = leftArea.removeFromTop(14);
    leftArea.removeFromTop(4);
    exportValue.setBounds(leftArea.removeFromTop(26));
    leftArea.removeFromTop(14);

    auto keyRow = leftArea.removeFromTop(26);
    keyBox.setBounds(keyRow.removeFromLeft(keyRow.getWidth() / 2 - 5));
    keyRow.removeFromLeft(10);
    scaleBox.setBounds(keyRow);
    leftArea.removeFromTop(12);

    const int sliderCount = juce::jmax(1, intentSliders.size());
    const int sliderHeight =
        juce::jlimit(20, 30, leftArea.getHeight() / sliderCount);
    for (auto* slider : intentSliders) {
      slider->setBounds(leftArea.removeFromTop(sliderHeight).reduced(0, 2));
    }

    // ---- centre ---------------------------------------------------------
    auto visual = centre.removeFromTop(centre.getHeight() - 66);
    visualizer->setBounds(visual);
    centre.removeFromTop(8);

    auto transportRow = centre;
    auto leftTransport = transportRow.removeFromLeft(360);
    generatePower->setBounds(leftTransport.removeFromLeft(112));
    leftTransport.removeFromLeft(8);
    playButton->setBounds(leftTransport.removeFromLeft(66));
    leftTransport.removeFromLeft(8);
    regenerateButton->setBounds(leftTransport.removeFromLeft(62));
    leftTransport.removeFromLeft(8);
    randomiseButton->setBounds(leftTransport.removeFromLeft(78));

    stepLeds->setBounds(transportRow.reduced(20, 14));

    // ---- right column ---------------------------------------------------
    auto rightArea = right.reduced(16, 14);
    sessionBounds = rightArea.removeFromTop(92);
    rightArea.removeFromTop(10);

    const int inspectorHeight = juce::jmin(rightArea.getHeight() - 132, 310);
    inspectorBounds = rightArea.removeFromTop(inspectorHeight);
    rightArea.removeFromTop(10);
    telemetryBounds = rightArea;
    auto inspector = inspectorBounds.reduced(10, 10);
    auto titleRow = inspector.removeFromTop(16);
    juce::ignoreUnused(titleRow);
    inspector.removeFromTop(16);  // subtitle drawn in paint
    inspector.removeFromTop(4);

    auto modelRow = inspector.removeFromTop(26);
    modelBox.setBounds(modelRow.removeFromLeft(modelRow.getWidth() * 3 / 5));
    modelRow.removeFromLeft(8);
    roleBox.setBounds(modelRow);
    inspector.removeFromTop(6);

    auto buttonRow = inspector.removeFromTop(24);
    muteButton.setBounds(buttonRow.removeFromLeft(56));
    buttonRow.removeFromLeft(6);
    soloButton.setBounds(buttonRow.removeFromLeft(56));
    buttonRow.removeFromLeft(6);
    droneButton.setBounds(buttonRow.removeFromLeft(66));
    inspector.removeFromTop(8);

    juce::Slider* sliders[] = {harmonics_, timbre_, morph_, decay_, lpg_, &pan_};
    for (auto* slider : sliders) {
      slider->setBounds(inspector.removeFromTop(19));
      inspector.removeFromTop(3);
    }

    inspector.removeFromTop(6);
    randomiseVoiceButton.setBounds(inspector.removeFromTop(24));

    // ---- console --------------------------------------------------------
    auto consoleArea = console.reduced(16, 12);
    auto stripsRow = consoleArea.removeFromTop(126);
    auto masterArea = stripsRow.removeFromRight(110);
    masterLabel.setBounds(masterArea.removeFromTop(14));
    master_.setBounds(masterArea.reduced(8));

    const int stripWidth = stripsRow.getWidth() / juce::jmax(1, strips.size());
    for (auto* strip : strips) {
      strip->setBounds(stripsRow.removeFromLeft(stripWidth).reduced(2, 0));
    }

    auto lower = consoleArea;
    lower.removeFromTop(8);
    midiModeBox.setBounds(lower.removeFromLeft(190).reduced(0, 8));
  }

  AcnaPlaitboxAudioProcessor& processor;
  std::unique_ptr<PlaitboxLookAndFeel> lookAndFeel;

  juce::ImageComponent logoTitle;
  juce::Label logoSub;
  juce::OwnedArray<TabButton> tabs;
  int activeTab = 0;
  int captureTick = 0;

  juce::Label voicesValue, generationValue, compositionValue, exportValue;
  juce::Rectangle<int> labelBounds[4];
  juce::Rectangle<int> sessionBounds, inspectorBounds, telemetryBounds;

  juce::ComboBox keyBox, scaleBox, midiModeBox;
  juce::OwnedArray<juce::Slider> intentSliders;
  std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>>
      intentAttachments;

  std::unique_ptr<Visualizer> visualizer;
  std::unique_ptr<StepLeds> stepLeds;
  std::unique_ptr<IconButton> playButton, regenerateButton, randomiseButton;
  std::unique_ptr<CapturePanel> capturePanel;
  std::unique_ptr<ComposePanel> composePanel;
  std::unique_ptr<ArrangePanel> arrangePanel;
  std::unique_ptr<PowerButton> generatePower;

  juce::OwnedArray<VoiceStrip> strips;
  int selectedVoice = 0;

  juce::Slider master_;
  juce::Label masterLabel;

  juce::ComboBox modelBox, roleBox;
  juce::OwnedArray<juce::Slider> inspectorSliders;
  juce::Slider* harmonics_ = nullptr;
  juce::Slider* timbre_ = nullptr;
  juce::Slider* morph_ = nullptr;
  juce::Slider* decay_ = nullptr;
  juce::Slider* lpg_ = nullptr;
  juce::Slider pan_;
  juce::TextButton muteButton, soloButton, droneButton;
  juce::TextButton randomiseVoiceButton;

  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
      masterAttachment;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
      keyAttachment, scaleAttachment, midiAttachment;

  std::function<void()> onRepaint;
  std::function<void()> onTabChanged;
};

// ===========================================================================
// Editor
// ===========================================================================

AcnaPlaitboxAudioProcessorEditor::AcnaPlaitboxAudioProcessorEditor(
    AcnaPlaitboxAudioProcessor& processor)
    : AudioProcessorEditor(&processor),
      impl_(std::make_unique<Impl>(processor)),
      processor_(processor) {
  impl_->onRepaint = [this] { repaint(); };
  impl_->onTabChanged = [this] { resized(); };

  setLookAndFeel(impl_->lookAndFeel.get());
  setSize(1200, 800);

  addAndMakeVisible(impl_->logoTitle);
  addAndMakeVisible(impl_->logoSub);
  for (auto* tab : impl_->tabs) {
    addAndMakeVisible(tab);
  }
  addAndMakeVisible(impl_->voicesValue);
  addAndMakeVisible(impl_->generationValue);
  addAndMakeVisible(impl_->compositionValue);
  addAndMakeVisible(impl_->exportValue);
  addAndMakeVisible(impl_->keyBox);
  addAndMakeVisible(impl_->scaleBox);
  for (auto* slider : impl_->intentSliders) {
    addAndMakeVisible(slider);
  }
  addAndMakeVisible(*impl_->visualizer);
  addAndMakeVisible(*impl_->stepLeds);
  addAndMakeVisible(*impl_->playButton);
  addAndMakeVisible(*impl_->regenerateButton);
  addAndMakeVisible(*impl_->randomiseButton);
  addAndMakeVisible(*impl_->generatePower);
  addAndMakeVisible(*impl_->capturePanel);
  impl_->capturePanel->setVisible(false);
  addAndMakeVisible(*impl_->composePanel);
  impl_->composePanel->setVisible(false);
  addAndMakeVisible(*impl_->arrangePanel);
  impl_->arrangePanel->setVisible(false);
  for (auto* strip : impl_->strips) {
    addAndMakeVisible(strip);
  }
  addAndMakeVisible(impl_->master_);
  addAndMakeVisible(impl_->masterLabel);
  addAndMakeVisible(impl_->modelBox);
  addAndMakeVisible(impl_->roleBox);
  for (auto* slider : impl_->inspectorSliders) {
    addAndMakeVisible(slider);
  }
  addAndMakeVisible(impl_->pan_);
  addAndMakeVisible(impl_->muteButton);
  addAndMakeVisible(impl_->soloButton);
  addAndMakeVisible(impl_->droneButton);
  addAndMakeVisible(impl_->randomiseVoiceButton);
  addAndMakeVisible(impl_->midiModeBox);

  impl_->refreshStripSelection();
  impl_->setTab(0);

  // Test/documentation hook: open directly on a given tab.
  if (const char* tab = std::getenv("ACNA_TAB")) {
    const int index = std::atoi(tab);
    if (index >= 0 && index < impl_->tabs.size()) {
      impl_->setTab(index);
    }
  }

  // Test/documentation hook: kick off an export on launch.
  if (const char* exportBars = std::getenv("ACNA_EXPORT_ON_START")) {
    const int bars = std::atoi(exportBars);
    if (bars > 0) {
      processor_.startExport(bars, true, true, true, true, 1);
    }
  }
  startTimerHz(30);
}

AcnaPlaitboxAudioProcessorEditor::~AcnaPlaitboxAudioProcessorEditor() {
  stopTimer();
  setLookAndFeel(nullptr);
}

void AcnaPlaitboxAudioProcessorEditor::paint(juce::Graphics& g) {
  g.fillAll(kBg);

  auto bounds = getLocalBounds();
  auto header = bounds.removeFromTop(64);
  auto console = bounds.removeFromBottom(200);
  auto left = bounds.removeFromLeft(258);
  auto right = bounds.removeFromRight(252);

  g.setColour(juce::Colour::fromRGB(16, 17, 22));
  g.fillRect(header);
  g.setColour(kStroke.withAlpha(0.8f));
  g.drawHorizontalLine(header.getBottom() - 1, 0.0f,
                       static_cast<float>(getWidth()));

  g.setColour(juce::Colour::fromRGB(16, 17, 22));
  g.fillRect(console);
  g.setColour(kStroke.withAlpha(0.8f));
  g.drawHorizontalLine(console.getY(), 0.0f, static_cast<float>(getWidth()));

  g.setColour(juce::Colour::fromRGB(14, 15, 19));
  g.fillRect(left);
  g.fillRect(right);
  g.setColour(kStroke.withAlpha(0.6f));
  g.drawVerticalLine(left.getRight() - 1, static_cast<float>(header.getBottom()),
                     static_cast<float>(console.getY()));
  g.drawVerticalLine(right.getX(), static_cast<float>(header.getBottom()),
                     static_cast<float>(console.getY()));

  g.setColour(kDim);
  g.setFont(font(9.5f, true));
  const char* labels[] = {"VOICES", "GENERATION", "COMPOSITION", "EXPORT"};
  for (int i = 0; i < 4; ++i) {
    g.drawText(labels[i], impl_->labelBounds[i], juce::Justification::centredLeft);
  }

  // Session panel.
  {
    auto panel = impl_->sessionBounds;
    drawPanel(g, panel, true);
    auto inner = panel.reduced(12, 10);
    g.setColour(kDim);
    g.setFont(font(9.5f, true));
    g.drawText("SESSION", inner.removeFromTop(14), juce::Justification::centredLeft);

    g.setFont(font(11.0f));
    auto line = [&](const juce::String& key, const juce::String& value) {
      auto row = inner.removeFromTop(14);
      g.setColour(kDim);
      g.drawText(key, row, juce::Justification::centredLeft);
      g.setColour(kText);
      g.drawText(value, row, juce::Justification::centredRight);
    };
    line("Bar", juce::String(impl_->processor.generator().currentBar() + 1));
    line("Tempo", juce::String(impl_->processor.generator().tempo(), 0) + " bpm");
    line("Section", impl_->processor.generator().structure().name);

    // Arc progress bar.
    auto arc = inner.removeFromTop(12);
    arc = arc.withSizeKeepingCentre(arc.getWidth(), 3);
    g.setColour(juce::Colour::fromRGB(38, 34, 52));
    g.fillRoundedRectangle(arc.toFloat(), 1.5f);
    const float progress = impl_->processor.generator().structure().arcProgress;
    g.setColour(kViolet);
    g.fillRoundedRectangle(
        arc.toFloat().withWidth(arc.getWidth() * juce::jlimit(0.0f, 1.0f, progress)),
        1.5f);
  }

  // Inspector panel.
  {
    auto panel = impl_->inspectorBounds;
    drawPanel(g, panel);
    auto inner = panel.reduced(12, 10);
    g.setColour(kDim);
    g.setFont(font(9.5f, true));
    g.drawText("VOICE " + juce::String(impl_->selectedVoice + 1) + "  /  DETAILS",
               inner.removeFromTop(14), juce::Justification::centredLeft);

    const auto& generator = impl_->processor.generator();
    const int generation = generator.motifGeneration(impl_->selectedVoice);
    const int motif = generator.motifId(impl_->selectedVoice);
    g.setColour(kVioletSoft);
    g.setFont(font(9.0f, true));
    g.drawText("MOTIF " + juce::String(motif).paddedLeft('0', 3) + "  Â·  GEN " +
                   juce::String(generation) +
                   (generator.motifReprise(impl_->selectedVoice) ? "  Â·  REPRISE" : ""),
               inner.removeFromTop(14), juce::Justification::centredLeft);
  }

  // Console footer: MIDI routing label and pad hint.
  {
    auto console = getLocalBounds().removeFromBottom(200);
    auto footer = console.reduced(18, 0).removeFromBottom(30);
    footer.removeFromLeft(206);  // leave space for the combo itself
    g.setColour(kDim.withAlpha(0.8f));
    g.setFont(font(9.0f));
    g.drawText("CLICK PAD: SELECT   |   SHIFT-CLICK: MUTE", footer,
               juce::Justification::centredLeft);
  }

  // Telemetry panel.
  if (!impl_->telemetryBounds.isEmpty()) {
    auto panel = impl_->telemetryBounds;
    drawPanel(g, panel, true);
    auto inner = panel.reduced(12, 10);
    g.setColour(kDim);
    g.setFont(font(9.5f, true));
    g.drawText("ENGINE", inner.removeFromTop(14), juce::Justification::centredLeft);
    g.setFont(font(11.0f));

    auto row = [&](const juce::String& key, const juce::String& value) {
      auto line = inner.removeFromTop(16);
      g.setColour(kDim);
      g.drawText(key, line, juce::Justification::centredLeft);
      g.setColour(kText);
      g.drawText(value, line, juce::Justification::centredRight);
    };

    row("Voices active",
        juce::String(impl_->processor.voices().activeVoiceCount()) + " / 16");
    row("CPU", juce::String(impl_->processor.cpuUsage() * 100.0, 1) + " %");
    row("Peak", juce::String(impl_->processor.outputPeak() > 0.0f
                                 ? juce::Decibels::gainToDecibels(
                                       impl_->processor.outputPeak())
                                 : -100.0f,
                             1) +
                    " dB");
    row("Master", juce::String(impl_->master_.getValue(), 1) + " dB");

    inner.removeFromTop(6);
    g.setColour(kDim.withAlpha(0.85f));
    g.setFont(font(9.5f));
    g.drawFittedText(
        "Autonomous engine: Euclidean layers, evolving motifs, harmonic drift.",
        inner.removeFromTop(30), juce::Justification::topLeft, 2);
  }

  if (impl_->activeTab > 3) {
    auto body = getLocalBounds();
    body.removeFromTop(64);
    body.removeFromBottom(200);
    body = body.reduced(260, 40);
    drawPanel(g, body, true);
    g.setColour(kText);
    g.setFont(font(20.0f, true));
    const char* names[] = {"GENERATE", "CAPTURE", "COMPOSE", "ARRANGE", "MIX",
                           "EXPORT"};
    g.drawText(names[impl_->activeTab], body, juce::Justification::centred);
    g.setColour(kDim);
    g.setFont(font(12.0f));
    g.drawText("Planned for a later milestone", body.translated(0, 26),
               juce::Justification::centred);
  }
}

void AcnaPlaitboxAudioProcessorEditor::resized() {
  impl_->layout(getLocalBounds());
}

bool AcnaPlaitboxAudioProcessorEditor::keyPressed(const juce::KeyPress& key) {
  if (acna::brandtheme::handleThemeKey(key)) {
    refreshBrandPalette();
    repaint();
    return true;
  }
  if (key == juce::KeyPress::spaceKey) {
    processor_.toggleTransport();
    return true;
  }

  const juce::juce_wchar character = key.getTextCharacter();
  if (character >= '1' && character <= '6') {
    impl_->setTab(static_cast<int>(character - '1'));
    return true;
  }
  if (character == 'c' || character == 'C') {
    processor_.captureMoment();
    if (impl_->activeTab == 1) {
      impl_->capturePanel->refresh();
    }
    return true;
  }
  if (character == 'b' || character == 'B') {
    processor_.developBranch();
    if (impl_->activeTab == 1) {
      impl_->capturePanel->refresh();
    }
    return true;
  }
  if (character == 's' || character == 'S') {
    processor_.generator().regenerate();
    return true;
  }
  if (character == 'r' || character == 'R') {
    processor_.randomiseAll();
    return true;
  }
  return false;
}

void AcnaPlaitboxAudioProcessorEditor::timerCallback() {
  processor_.syncCaptureSettings();
  processor_.syncArrangement();

  const bool running = processor_.generator().running() &&
                       processor_.generator().generating();
  impl_->playButton->setButtonText(running ? "PAUSE" : "PLAY");

  impl_->visualizer->push(processor_.outputPeak() * 3.0f);
  impl_->stepLeds->setState(processor_.generator().currentStep(),
                            processor_.generator().currentBar(),
                            running);

  for (int i = 0; i < impl_->strips.size(); ++i) {
    impl_->strips[i]->setActivity(processor_.generator().activity(i));
    impl_->strips[i]->updateFromProcessor();
  }

  if (auto* param = processor_.parameters().getParameter("generate")) {
    impl_->generatePower->setToggleState(param->getValue() > 0.5f,
                                         juce::dontSendNotification);
  }

  if (impl_->activeTab == 0) {
    // The session panel shows live bar/tempo/seed values.
    repaint(impl_->sessionBounds);
  }

  ++impl_->captureTick;
  if (impl_->activeTab == 1 && (impl_->captureTick % 15) == 0) {
    impl_->capturePanel->refresh();
  }
  if (impl_->activeTab == 2) {
    if ((impl_->captureTick % 6) == 0 || impl_->processor.exportRunning()) {
      impl_->composePanel->refresh();
    }
  }
  if (impl_->activeTab == 3 && (impl_->captureTick % 10) == 0) {
    impl_->arrangePanel->refresh();
  }
}

