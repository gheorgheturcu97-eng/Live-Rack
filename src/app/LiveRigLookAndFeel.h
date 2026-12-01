#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace liverig
{

/** Visual style: "glass + vintage".
    - Glass: translucent rounded panels with a specular top highlight and a soft
      edge, in the spirit of Apple's Liquid Glass. JUCE has no real backdrop blur,
      so the frosting is simulated with layered gradients.
    - Vintage: warm walnut/charcoal background, brass and cream accents, amber
      display text, warm LED colours on the meters.
    Purely cosmetic: no effect on audio processing. */
class LiveRigLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    struct Palette
    {
        static inline const juce::Colour bgTop       { 0xff241e18 };
        static inline const juce::Colour bgBottom    { 0xff0d0b09 };
        static inline const juce::Colour cream       { 0xffefe4cc };
        static inline const juce::Colour creamDim    { 0xffb8ab90 };
        static inline const juce::Colour brass       { 0xffd4ad6a };
        static inline const juce::Colour brassDark   { 0xff7a5f33 };
        static inline const juce::Colour amber       { 0xffffb648 };
        static inline const juce::Colour ledGreen    { 0xff9ad46a };
        static inline const juce::Colour ledAmber    { 0xfff2b544 };
        static inline const juce::Colour ledRed      { 0xffff5536 };
        static inline const juce::Colour dangerRed   { 0xffc0382a };
        static inline const juce::Colour safeGreen   { 0xff3f8f4e };
    };

    LiveRigLookAndFeel();

    /** Frosted-glass panel: translucent body, specular top highlight, fine rim. */
    static void drawGlassPanel (juce::Graphics&, juce::Rectangle<float> area, float cornerRadius = 14.0f,
                                juce::Colour tint = juce::Colours::white, float strength = 1.0f);

    /** Small engraved caption in the vintage style (small caps, letter-spaced). */
    static void drawEngravedLabel (juce::Graphics&, const juce::String& text, juce::Rectangle<int> area,
                                   juce::Justification just = juce::Justification::centredLeft);

    static void drawBackground (juce::Graphics&, juce::Rectangle<int> area);

    // LookAndFeel overrides
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOverButton, bool isButtonDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isMouseOverButton, bool isButtonDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool isMouseOverButton, bool isButtonDown) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;

    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height,
                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                        bool isMouseOver, bool isMouseDown) override;

    void drawTabButton (juce::TabBarButton&, juce::Graphics&, bool isMouseOver, bool isMouseDown) override;
    void drawTabbedButtonBarBackground (juce::TabbedButtonBar&, juce::Graphics&) override {}
    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&, int, int) override {}
    int getTabButtonBestWidth (juce::TabBarButton&, int tabDepth) override { return 110 + tabDepth / 4; }

    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
};

} // namespace liverig
