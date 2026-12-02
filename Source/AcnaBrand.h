/*
    AcnaBrand.h
    ACNA Audio brand drawing helpers.

    The geometry mirrors ACNA Audio Branding/acna-logo.svg. Use these helpers
    instead of drawing text-only "ACNA" marks so every plug-in header matches
    the official logo.
*/
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace acna::brand
{
    inline const juce::Colour ink         { 0xff141414 };
    inline const juce::Colour copper      { 0xffa3501e };
    inline const juce::Colour paper       { 0xfff5f5f3 };
    inline const juce::Colour night       { 0xff0e0e0f };
    inline const juce::Colour lightInk    { 0xfff5f5f3 };
    inline const juce::Colour lightCopper { 0xffa3501e };

    // ACNA Brand System V1 supporting tokens.
    inline const juce::Colour obsidian    { 0xff0e0e0f };
    inline const juce::Colour acnaBlack   { 0xff141414 };
    inline const juce::Colour carbon      { 0xff1b1b1d };
    inline const juce::Colour carbonAlt   { 0xff252525 };
    inline const juce::Colour stone       { 0xff3a3a3d };
    inline const juce::Colour technicalGrey { 0xffa6a6a6 };
    inline const juce::Colour warmGrey    { 0xffa7a7a2 };
    inline const juce::Colour warmSilver  { 0xffd4d0ca };
    inline const juce::Colour porcelain   { 0xffffffff };

    /** Draw the A + waveform mark inside the given square-ish area. */
    inline void drawMark (juce::Graphics& g,
                          juce::Rectangle<float> area,
                          juce::Colour markColour = lightInk,
                          juce::Colour accent = lightCopper)
    {
        constexpr float sourceW = 650.0f;   // x 145..795
        constexpr float sourceH = 568.0f;   // y 61..629
        const float scale = juce::jmin (area.getWidth() / sourceW,
                                        area.getHeight() / sourceH);
        if (scale <= 0.0f)
            return;

        const float originX = area.getX() + (area.getWidth()  - sourceW * scale) * 0.5f - 145.0f * scale;
        const float originY = area.getY() + (area.getHeight() - sourceH * scale) * 0.5f - 61.0f * scale;
        auto px = [&] (float x) { return originX + x * scale; };
        auto py = [&] (float y) { return originY + y * scale; };

        // Orbit
        g.setColour (accent);
        g.drawEllipse (juce::Rectangle<float> (px (235.0f), py (95.0f), 470.0f * scale, 470.0f * scale),
                       juce::jmax (0.75f, 7.0f * scale));

        // A legs
        juce::Path legs;
        legs.startNewSubPath (px (190.0f), py (625.0f));
        legs.lineTo (px (425.0f), py (160.0f));
        legs.lineTo (px (495.0f), py (160.0f));
        legs.lineTo (px (260.0f), py (625.0f));
        legs.closeSubPath();
        legs.startNewSubPath (px (750.0f), py (625.0f));
        legs.lineTo (px (515.0f), py (160.0f));
        legs.lineTo (px (445.0f), py (160.0f));
        legs.lineTo (px (680.0f), py (625.0f));
        legs.closeSubPath();
        g.setColour (markColour);
        g.fillPath (legs);

        // Horizon and axis
        g.fillRect (px (145.0f), py (427.0f), 650.0f * scale, juce::jmax (1.0f, 7.0f * scale));
        g.fillRect (px (467.0f), py (72.0f), juce::jmax (1.0f, 6.0f * scale), 540.0f * scale);
        g.fillEllipse (px (470.0f) - 11.0f * scale, py (72.0f) - 11.0f * scale,
                       22.0f * scale, 22.0f * scale);
        g.fillEllipse (px (470.0f) - 11.0f * scale, py (618.0f) - 11.0f * scale,
                       22.0f * scale, 22.0f * scale);

        // Copper dome: the top half of a circle, closed on the diameter.
        juce::Path dome;
        dome.addCentredArc (px (470.0f), py (430.0f), 115.0f * scale, 115.0f * scale, 0.0f,
                            -juce::MathConstants<float>::halfPi,
                             juce::MathConstants<float>::halfPi,
                            true);
        dome.closeSubPath();
        g.setColour (accent);
        g.fillPath (dome);

        // Waveform shoulders
        juce::Path wave;
        wave.startNewSubPath (px (260.0f), py (430.0f));
        wave.lineTo (px (335.0f), py (430.0f));
        wave.lineTo (px (382.0f), py (398.0f));
        wave.lineTo (px (410.0f), py (430.0f));
        wave.lineTo (px (442.0f), py (430.0f));
        wave.quadraticTo (px (470.0f), py (418.0f), px (498.0f), py (430.0f));
        wave.lineTo (px (530.0f), py (430.0f));
        wave.lineTo (px (558.0f), py (398.0f));
        wave.lineTo (px (605.0f), py (430.0f));
        wave.lineTo (px (680.0f), py (430.0f));
        g.setColour (markColour);
        g.strokePath (wave, juce::PathStrokeType (juce::jmax (0.75f, 12.0f * scale),
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));

        // Central flame
        juce::Path flame;
        flame.startNewSubPath (px (438.0f), py (438.0f));
        flame.cubicTo (px (444.0f), py (400.0f), px (452.0f), py (355.0f), px (460.0f), py (320.0f));
        flame.cubicTo (px (465.0f), py (300.0f), px (468.0f), py (292.0f), px (470.0f), py (290.0f));
        flame.cubicTo (px (472.0f), py (292.0f), px (475.0f), py (300.0f), px (480.0f), py (320.0f));
        flame.cubicTo (px (488.0f), py (355.0f), px (496.0f), py (400.0f), px (502.0f), py (438.0f));
        flame.closeSubPath();
        g.fillPath (flame);
    }

    /** Draw the ACNA wordmark (and optionally AUDIO) with the suite fonts. */
    inline void drawWordmark (juce::Graphics& g,
                              juce::Rectangle<float> area,
                              juce::Colour markColour = lightInk,
                              juce::Colour accent = lightCopper,
                              bool includeAudio = true)
    {
        const float audioHeight = includeAudio ? area.getHeight() * 0.26f : 0.0f;
        const float acnaHeight = area.getHeight() - audioHeight;
        const float acnaFont = juce::jmax (6.0f, acnaHeight * 0.92f);

        g.setColour (markColour);
        auto acnaFontObj = juce::Font (juce::FontOptions (acnaFont).withStyle ("Bold"));
        acnaFontObj = acnaFontObj.withExtraKerningFactor (0.06f);
        g.setFont (acnaFontObj);
        g.drawText ("ACNA", area.withHeight (acnaHeight),
                    juce::Justification::centredLeft, false);

        if (includeAudio)
        {
            g.setColour (accent);
            auto audioFontObj = juce::Font (juce::FontOptions (juce::jmax (5.0f, audioHeight * 0.92f)));
            audioFontObj = audioFontObj.withExtraKerningFactor (0.42f);
            g.setFont (audioFontObj);
            g.drawText ("AUDIO", area.withTrimmedTop (acnaHeight),
                        juce::Justification::centredLeft, false);
        }
    }

    /** Mark plus ACNA/AUDIO wordmark, laid out horizontally. */
    inline void drawLockup (juce::Graphics& g,
                            juce::Rectangle<float> area,
                            juce::Colour markColour = lightInk,
                            juce::Colour accent = lightCopper,
                            bool includeAudio = true)
    {
        if (area.getWidth() <= 0.0f || area.getHeight() <= 0.0f)
            return;

        const float markSize = juce::jmin (area.getHeight(), area.getWidth() * 0.32f);
        const float gap = markSize * 0.22f;
        const juce::Rectangle<float> markArea (area.getX(), area.getY() + (area.getHeight() - markSize) * 0.5f,
                                               markSize, markSize);
        drawMark (g, markArea, markColour, accent);
        drawWordmark (g, area.withTrimmedLeft (markSize + gap), markColour, accent, includeAudio);
    }

    /** Mark plus "ACNA" only, for tight header areas. */
    inline void drawCompact (juce::Graphics& g,
                             juce::Rectangle<float> area,
                             juce::Colour markColour = lightInk,
                             juce::Colour accent = lightCopper)
    {
        drawLockup (g, area, markColour, accent, false);
    }

    /** Render the mark into an image, for juce::Label::setImage() and similar. */
    inline juce::Image makeMarkImage (int size,
                                      juce::Colour markColour = lightInk,
                                      juce::Colour accent = lightCopper)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, size), juce::jmax (1, size), true);
        juce::Graphics g (image);
        drawMark (g, juce::Rectangle<float> (0.0f, 0.0f, (float) size, (float) size), markColour, accent);
        return image;
    }

    /** A compact branded About panel used by the suite's About commands. */
    class AboutComponent final : public juce::Component
    {
    public:
        AboutComponent (juce::String productName, juce::String versionText, juce::String blurb)
            : product (std::move (productName)), version (std::move (versionText)), text (std::move (blurb))
        {
            closeButton.onClick = [this]
            {
                if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                {
                    dialog->exitModalState (0);
                    dialog->setVisible (false);
                }
            };
            addAndMakeVisible (closeButton);
            setSize (460, 270);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (night);
            drawLockup (g, { 24.0f, 20.0f, 260.0f, 64.0f }, lightInk, lightCopper, true);

            g.setColour (lightInk);
            g.setFont (juce::Font (juce::FontOptions (22.0f).withStyle ("Bold")));
            g.drawText (product, 24, 100, 412, 28, juce::Justification::centredLeft);

            g.setColour (lightCopper);
            g.setFont (juce::Font (juce::FontOptions (11.0f)));
            g.drawText ("Version " + version, 24, 128, 412, 18, juce::Justification::centredLeft);

            g.setColour (lightInk.withAlpha (0.82f));
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawFittedText (text, 24, 154, 412, 72, juce::Justification::topLeft, 4);
        }

        void resized() override
        {
            closeButton.setBounds (getWidth() - 100, getHeight() - 38, 76, 26);
        }

    private:
        juce::String product, version, text;
        juce::TextButton closeButton { "Close" };
    };

    inline void showAbout (juce::Component* parent,
                           const juce::String& product,
                           const juce::String& version,
                           const juce::String& text)
    {
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (new AboutComponent (product, version, text));
        options.dialogTitle = "About " + product;
        options.dialogBackgroundColour = night;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = false;
        options.componentToCentreAround = parent;
        options.launchAsync();
    }
}
