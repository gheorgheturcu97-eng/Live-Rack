#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace liverig
{

/** Visual style: vintage studio hardware.
    - Dark brushed-metal faceplates with bevelled edges and corner screws,
      walnut end-cheeks on the main window.
    - Rectangular push buttons with relief; lit (backlit) colour when active.
    - Engraved brass captions, cream text, amber display, warm LED meters.
    - Faders with a metal cap in a recessed slot; black knobs with a cream pointer.
    Purely cosmetic: no effect on audio processing. */
class LiveRigLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    struct Palette
    {
        static inline const juce::Colour bgTop       { 0xff2a2622 };
        static inline const juce::Colour bgBottom    { 0xff15120f };
        static inline const juce::Colour plate       { 0xff2e2a26 };
        static inline const juce::Colour plateDark   { 0xff1c1916 };
        static inline const juce::Colour walnut      { 0xff4a2c17 };
        static inline const juce::Colour walnutDark  { 0xff2a170b };
        static inline const juce::Colour cream       { 0xffefe4cc };
        static inline const juce::Colour creamDim    { 0xffb8ab90 };
        static inline const juce::Colour brass       { 0xffd4ad6a };
        static inline const juce::Colour brassDark   { 0xff7a5f33 };
        static inline const juce::Colour amber       { 0xffffb648 };
        static inline const juce::Colour ledGreen    { 0xff9ad46a };
        static inline const juce::Colour ledAmber    { 0xfff2b544 };
        static inline const juce::Colour ledRed      { 0xffff5536 };
        static inline const juce::Colour dangerRed   { 0xffb3332a };
        static inline const juce::Colour safeGreen   { 0xff3f8f4e };
    };

    LiveRigLookAndFeel();

    /** Brushed-metal faceplate with bevel and corner screws. `tint` lightly
        colours the plate (e.g. amber for the status display bay). */
    static void drawPanel (juce::Graphics&, juce::Rectangle<float> area, float cornerRadius = 4.0f,
                           juce::Colour tint = juce::Colours::transparentBlack, float strength = 1.0f);

    /** Small engraved caption (small caps, letter-spaced, brass). */
    static void drawEngravedLabel (juce::Graphics&, const juce::String& text, juce::Rectangle<int> area,
                                   juce::Justification just = juce::Justification::centredLeft);

    /** Window background: dark grained metal with walnut end-cheeks. */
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

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                           float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPosProportional,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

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
