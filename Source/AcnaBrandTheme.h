/*
    AcnaBrandTheme.h
    ACNA Audio Brand System V1 theme engine.

    Three switchable environments:
        Dark       â€” Obsidian / Carbon / Copper / Porcelain
        Light      â€” Porcelain / Warm Silver / Copper / Black
        Technical  â€” Porcelain paper, warm silver rules, calibration marks

    Each product keeps copper as the parent accent and adds one restrained
    secondary accent. The palette is global per plug-in process; changing the
    mode rebuilds the palette, notifies theme headers and repaints every
    top-level component.

    Keyboard shortcut: Ctrl+Shift+T cycles Light -> Dark -> Technical.
*/
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <functional>
#include <vector>

namespace acna::brandtheme
{
    enum class Mode { Light, Dark, Technical };

    enum class Product
    {
        Default,
        Automod,
        Breaks,
        Capture,
        Contort,
        Disfigure,
        Dislocate,
        Duplik8,
        Fracture,
        Hydra,
        Idm,
        Modular,
        Paracosm,
        Phraz3,
        Plaitbox,
        Shiftr,
        Simulacra,
        Soundbash,
        Temporal,
        Wvnder,
    };

    struct Palette
    {
        juce::Colour background;
        juce::Colour backgroundAlt;
        juce::Colour surface;
        juce::Colour surfaceAlt;
        juce::Colour inset;
        juce::Colour border;
        juce::Colour borderStrong;
        juce::Colour text;
        juce::Colour textMuted;
        juce::Colour textFaint;
        juce::Colour accent;
        juce::Colour accentDim;
        juce::Colour accentSoft;
        juce::Colour secondary;
        juce::Colour secondaryDim;
        juce::Colour secondarySoft;
        juce::Colour success;
        juce::Colour warning;
        juce::Colour danger;
        juce::Colour ink;
        juce::Colour paper;
        bool technical = false;
    };

    // Brand System V1 tokens
    inline const juce::Colour obsidian    { 0xff0e0e0f };
    inline const juce::Colour acnaBlack   { 0xff141414 };
    inline const juce::Colour carbon      { 0xff1b1b1d };
    inline const juce::Colour carbonAlt   { 0xff252525 };
    inline const juce::Colour stone       { 0xff3a3a3d };
    inline const juce::Colour technicalGrey { 0xffa6a6a6 };
    inline const juce::Colour warmGrey    { 0xffa7a7a2 };
    inline const juce::Colour warmSilver  { 0xffd4d0ca };
    inline const juce::Colour porcelain   { 0xffffffff };
    inline const juce::Colour paper       { 0xfff5f5f3 };
    inline const juce::Colour copper      { 0xffa3501e };

    inline Mode currentMode = Mode::Dark;
    inline Product currentProduct = Product::Default;
    inline bool paletteDirty = true;

    inline struct EnvironmentThemeInit
    {
        EnvironmentThemeInit()
        {
            const auto value = juce::SystemStats::getEnvironmentVariable ("ACNA_THEME", {});
            if (value.isNotEmpty())
            {
                const auto mode = value.trim().toLowerCase();
                if (mode == "light")          currentMode = Mode::Light;
                else if (mode == "technical") currentMode = Mode::Technical;
                else if (mode == "dark")      currentMode = Mode::Dark;
                paletteDirty = true;
            }
        }
    } environmentThemeInit;

    inline std::vector<std::function<void()>>& listeners()
    {
        static std::vector<std::function<void()>> list;
        return list;
    }

    inline void addListener (std::function<void()> fn)
    {
        if (fn)
            listeners().push_back (std::move (fn));
    }

    inline const char* modeName (Mode mode)
    {
        switch (mode)
        {
            case Mode::Light:     return "Light";
            case Mode::Dark:      return "Dark";
            case Mode::Technical: return "Technical";
        }
        return "Dark";
    }

    inline juce::Colour secondaryAccent (Product product)
    {
        switch (product)
        {
            case Product::Breaks:    return juce::Colour (0xffc4553d); // muted vermilion
            case Product::Simulacra: return juce::Colour (0xff6b4c9a); // deep violet
            case Product::Shiftr:    return juce::Colour (0xff2e7d74); // oxidised teal
            case Product::Phraz3:    return juce::Colour (0xffc98a2e); // warm amber
            case Product::Plaitbox:  return juce::Colour (0xff7a8b4a); // muted olive
            case Product::Paracosm:  return juce::Colour (0xff3c5a9a); // deep blue
            case Product::Dislocate: return juce::Colour (0xff8e2f3c); // dark crimson
            case Product::Capture:   return juce::Colour (0xff6f8f7a); // muted sage
            case Product::Contort:   return juce::Colour (0xff9e4a3a); // oxidised red
            case Product::Disfigure: return juce::Colour (0xff7a5a9a); // muted violet
            case Product::Duplik8:   return juce::Colour (0xff3a7d8c); // deep cyan
            case Product::Fracture:  return juce::Colour (0xffc4553d); // muted vermilion
            case Product::Hydra:     return juce::Colour (0xff2e6f7d); // deep teal
            case Product::Idm:       return juce::Colour (0xff8a9a3a); // muted olive
            case Product::Modular:   return juce::Colour (0xff8a847a); // warm silver stone
            case Product::Soundbash: return juce::Colour (0xff8a3a6a); // deep magenta
            case Product::Temporal:  return juce::Colour (0xff4a4a8a); // deep indigo
            case Product::Wvnder:    return juce::Colour (0xff6a5a9a); // cool violet
            case Product::Automod:   return juce::Colour (0xff4a7d8a); // teal slate
            case Product::Default:   break;
        }
        return copper;
    }

    inline Palette makePalette (Mode mode, Product product)
    {
        Palette p;
        p.ink = acnaBlack;
        p.paper = (mode == Mode::Dark) ? paper : porcelain;
        p.accent = copper;
        p.secondary = secondaryAccent (product);
        p.secondaryDim = p.secondary.darker (0.48f);
        p.secondarySoft = p.secondary.brighter (0.35f);

        if (mode == Mode::Dark)
        {
            p.background = obsidian;
            p.backgroundAlt = acnaBlack;
            p.surface = carbon;
            p.surfaceAlt = carbonAlt;
            p.inset = juce::Colour (0xff09090a);
            p.border = juce::Colour (0xff2e2e30);
            p.borderStrong = stone;
            p.text = paper;
            p.textMuted = warmGrey;
            p.textFaint = juce::Colour (0xff6e6e6b);
            p.accentDim = juce::Colour (0xff6e3614);
            p.accentSoft = juce::Colour (0xffd07a45);
            p.success = juce::Colour (0xff6faf7a);
            p.warning = juce::Colour (0xffd9a441);
            p.danger = juce::Colour (0xffb4453b);
        }
        else if (mode == Mode::Light)
        {
            p.background = porcelain;
            p.backgroundAlt = paper;
            p.surface = paper;
            p.surfaceAlt = juce::Colour (0xffedebe7);
            p.inset = juce::Colour (0xffe4e1dc);
            p.border = warmSilver;
            p.borderStrong = juce::Colour (0xffb9b3ab);
            p.text = acnaBlack;
            p.textMuted = juce::Colour (0xff6b6b68);
            p.textFaint = technicalGrey;
            p.accentDim = juce::Colour (0xff7a3a16);
            p.accentSoft = juce::Colour (0xffc97948);
            p.success = juce::Colour (0xff3f7a4a);
            p.warning = juce::Colour (0xffa66a12);
            p.danger = juce::Colour (0xff9e3b32);
        }
        else
        {
            p.background = paper;
            p.backgroundAlt = juce::Colour (0xffedebe7);
            p.surface = porcelain;
            p.surfaceAlt = juce::Colour (0xfff0eee9);
            p.inset = juce::Colour (0xffe6e2db);
            p.border = juce::Colour (0xffc9c4bc);
            p.borderStrong = technicalGrey;
            p.text = acnaBlack;
            p.textMuted = juce::Colour (0xff5f5f5c);
            p.textFaint = juce::Colour (0xff8f8f8a);
            p.accentDim = juce::Colour (0xff7a3a16);
            p.accentSoft = juce::Colour (0xffc97948);
            p.success = juce::Colour (0xff3f7a4a);
            p.warning = juce::Colour (0xffa66a12);
            p.danger = juce::Colour (0xff9e3b32);
            p.technical = true;
        }

        return p;
    }

    inline Palette& mutablePalette()
    {
        static Palette palette = makePalette (currentMode, currentProduct);
        if (paletteDirty)
        {
            palette = makePalette (currentMode, currentProduct);
            paletteDirty = false;
        }
        return palette;
    }

    inline const Palette& palette()
    {
        return mutablePalette();
    }

    inline void repaintAll()
    {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = 0; i < desktop.getNumComponents(); ++i)
        {
            if (auto* component = desktop.getComponent (i))
            {
                component->sendLookAndFeelChange();
                component->repaint();
            }
        }
    }

    inline void notify()
    {
        for (auto& fn : listeners())
            if (fn)
                fn();

        repaintAll();
    }

    inline void setMode (Mode mode)
    {
        if (currentMode == mode)
            return;

        currentMode = mode;
        paletteDirty = true;
        notify();
    }

    inline void setProduct (Product product)
    {
        if (currentProduct == product)
            return;

        currentProduct = product;
        paletteDirty = true;
        notify();
    }

    inline void cycleMode()
    {
        switch (currentMode)
        {
            case Mode::Dark:      setMode (Mode::Light); break;
            case Mode::Light:     setMode (Mode::Technical); break;
            case Mode::Technical: setMode (Mode::Dark); break;
        }
    }

    inline bool handleThemeKey (const juce::KeyPress& key)
    {
        const auto mods = key.getModifiers();
        if (mods.isCtrlDown() && mods.isShiftDown()
            && (key.getKeyCode() == 'T' || key.getKeyCode() == 't'))
        {
            cycleMode();
            return true;
        }
        return false;
    }

    inline juce::Font displayFont (float size, bool bold = true)
    {
        return juce::Font (juce::FontOptions ("Space Grotesk", size,
                                              bold ? juce::Font::bold : juce::Font::plain));
    }

    inline juce::Font uiFont (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions ("Inter", size,
                                              bold ? juce::Font::bold : juce::Font::plain));
    }

    inline juce::Font monoFont (float size)
    {
        return juce::Font (juce::FontOptions ("IBM Plex Mono", size, juce::Font::plain));
    }

    inline void drawTechnicalGrid (juce::Graphics& g, juce::Rectangle<float> area,
                                   juce::Colour colour, float spacing = 24.0f, float alpha = 0.25f)
    {
        g.setColour (colour.withAlpha (alpha));
        for (float x = area.getX(); x <= area.getRight(); x += spacing)
            g.drawVerticalLine ((int) x, area.getY(), area.getBottom());
        for (float y = area.getY(); y <= area.getBottom(); y += spacing)
            g.drawHorizontalLine ((int) y, area.getX(), area.getRight());
    }

    inline void drawCalibrationMarks (juce::Graphics& g, juce::Rectangle<float> area,
                                      juce::Colour colour, int count = 16, float alpha = 0.5f)
    {
        g.setColour (colour.withAlpha (alpha));
        const float step = area.getWidth() / (float) juce::jmax (1, count);
        for (int i = 0; i <= count; ++i)
        {
            const float x = area.getX() + step * (float) i;
            const float h = (i % 4 == 0) ? area.getHeight() * 0.10f : area.getHeight() * 0.05f;
            g.drawVerticalLine ((int) x, area.getBottom() - h, area.getBottom());
        }
    }

    inline void drawArcPattern (juce::Graphics& g, juce::Rectangle<float> area,
                                juce::Colour colour, int rings = 5, float alpha = 0.18f)
    {
        g.setColour (colour.withAlpha (alpha));
        const auto centre = area.getCentre();
        const float maxRadius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
        for (int i = 1; i <= rings; ++i)
        {
            const float radius = maxRadius * (float) i / (float) rings;
            g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.0f);
        }
    }

    inline void drawSignalTrace (juce::Graphics& g, juce::Rectangle<float> area,
                                 juce::Colour colour, float phase = 0.0f, float alpha = 0.55f)
    {
        juce::Path path;
        const int steps = juce::jmax (2, (int) area.getWidth());
        for (int i = 0; i < steps; ++i)
        {
            const float t = (float) i / (float) (steps - 1);
            const float x = area.getX() + area.getWidth() * t;
            const float wave = std::sin ((t * 2.0f + phase) * juce::MathConstants<float>::twoPi)
                               * 0.32f
                               + std::sin ((t * 5.0f + phase * 0.7f) * juce::MathConstants<float>::twoPi)
                               * 0.14f;
            const float y = area.getCentreY() - wave * area.getHeight() * 0.5f;
            if (i == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }
        g.setColour (colour.withAlpha (alpha));
        g.strokePath (path, juce::PathStrokeType (1.2f));
    }

    /** Call once from a theme header to pin the product accent. */
    inline void initProduct (Product product)
    {
        currentProduct = product;
        paletteDirty = true;
    }

    /** Re-apply the current palette to a theme header's mutable colours. */
    template <typename ApplyFn>
    inline void applyTo (ApplyFn&& apply)
    {
        const auto& p = palette();
        apply (p);
    }
}

