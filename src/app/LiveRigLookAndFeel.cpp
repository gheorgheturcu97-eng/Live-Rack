#include "LiveRigLookAndFeel.h"

namespace liverig
{

using P = LiveRigLookAndFeel::Palette;

namespace
{
    /** Raised bevel: light top edge, dark bottom edge (reversed when sunken). */
    void bevel (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool sunken, float alpha = 1.0f)
    {
        const auto light = juce::Colours::white.withAlpha (0.16f * alpha);
        const auto dark = juce::Colours::black.withAlpha (0.65f * alpha);
        g.setGradientFill (juce::ColourGradient (sunken ? dark : light, r.getX(), r.getY(),
                                                 sunken ? light : dark, r.getX(), r.getBottom(), false));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    void screw (juce::Graphics& g, juce::Point<float> c, float d)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8c857a), c.x - d * 0.3f, c.y - d * 0.3f,
                                                 juce::Colour (0xff3a3632), c.x + d * 0.4f, c.y + d * 0.4f, true));
        g.fillEllipse (c.x - d * 0.5f, c.y - d * 0.5f, d, d);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawEllipse (c.x - d * 0.5f, c.y - d * 0.5f, d, d, 0.8f);
        g.drawLine (c.x - d * 0.32f, c.y + d * 0.12f, c.x + d * 0.32f, c.y - d * 0.12f, 1.1f); // slot
    }

    /** Fine horizontal grain for brushed metal. Deterministic. */
    void grain (juce::Graphics& g, juce::Rectangle<float> r, float alpha)
    {
        juce::Random rng (1234);
        for (float y = r.getY() + 1.0f; y < r.getBottom(); y += 2.0f)
        {
            g.setColour ((rng.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (alpha * rng.nextFloat()));
            g.drawHorizontalLine ((int) y, r.getX() + 2.0f, r.getRight() - 2.0f);
        }
    }
}

LiveRigLookAndFeel::LiveRigLookAndFeel()
{
    setColourScheme (getDarkColourScheme());

    setColour (juce::ResizableWindow::backgroundColourId, P::bgBottom);
    setColour (juce::Label::textColourId, P::cream);
    setColour (juce::TextButton::buttonColourId, P::plate);
    setColour (juce::TextButton::textColourOffId, P::cream);
    setColour (juce::TextButton::textColourOnId, P::cream);
    setColour (juce::ComboBox::textColourId, P::cream);
    setColour (juce::ComboBox::arrowColourId, P::brass);
    setColour (juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ToggleButton::textColourId, P::cream);
    setColour (juce::TextEditor::textColourId, P::amber);
    setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::highlightColourId, P::amber.withAlpha (0.25f));
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1d1915));
    setColour (juce::PopupMenu::textColourId, P::cream);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, P::brass.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::ScrollBar::thumbColourId, P::brass.withAlpha (0.6f));
    setColour (juce::Slider::textBoxTextColourId, P::amber);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0d0b09));
    setColour (juce::Slider::textBoxOutlineColourId, P::brassDark);
    setColour (juce::Slider::trackColourId, P::brass);
    setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff100d0a));
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff1d1915));
    setColour (juce::TooltipWindow::textColourId, P::cream);
    setColour (juce::TooltipWindow::outlineColourId, P::brass.withAlpha (0.5f));
}

//==============================================================================
void LiveRigLookAndFeel::drawBackground (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto r = area.toFloat();

    g.setGradientFill (juce::ColourGradient (P::bgTop, r.getX(), r.getY(), P::bgBottom, r.getX(), r.getBottom(), false));
    g.fillRect (r);
    grain (g, r, 0.035f);

    // Walnut end-cheeks, like the sides of an old rack unit.
    const float cheek = juce::jmin (12.0f, r.getWidth() * 0.02f);
    for (auto side : { r.withWidth (cheek), r.withLeft (r.getRight() - cheek) })
    {
        g.setGradientFill (juce::ColourGradient (P::walnut, side.getX(), side.getY(),
                                                 P::walnutDark, side.getRight(), side.getY(), false));
        g.fillRect (side);
        juce::Random rng (77);
        for (float x = side.getX() + 1.0f; x < side.getRight(); x += 1.5f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.08f + 0.12f * rng.nextFloat()));
            g.drawVerticalLine ((int) x, side.getY(), side.getBottom());
        }
    }
}

void LiveRigLookAndFeel::drawPanel (juce::Graphics& g, juce::Rectangle<float> r, float radius,
                                    juce::Colour tint, float strength)
{
    // Shadow under the plate
    g.setColour (juce::Colours::black.withAlpha (0.45f * strength));
    g.fillRoundedRectangle (r.translated (0.0f, 2.0f), radius);

    g.setGradientFill (juce::ColourGradient (P::plate, r.getX(), r.getY(), P::plateDark, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, radius);

    if (! tint.isTransparent())
    {
        g.setColour (tint.withAlpha (0.05f * strength));
        g.fillRoundedRectangle (r, radius);
    }

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.toNearestInt());
        grain (g, r, 0.05f);
    }

    bevel (g, r, radius, false, strength);

    // Thin brass inlay just inside the edge
    g.setColour (P::brassDark.withAlpha (0.35f * strength));
    g.drawRoundedRectangle (r.reduced (4.0f), juce::jmax (1.0f, radius - 2.0f), 0.8f);

    if (r.getWidth() > 120.0f && r.getHeight() > 60.0f)
    {
        const float d = 7.0f, inset = 8.0f;
        screw (g, { r.getX() + inset, r.getY() + inset }, d);
        screw (g, { r.getRight() - inset, r.getY() + inset }, d);
        screw (g, { r.getX() + inset, r.getBottom() - inset }, d);
        screw (g, { r.getRight() - inset, r.getBottom() - inset }, d);
    }
}

void LiveRigLookAndFeel::drawEngravedLabel (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area,
                                            juce::Justification just)
{
    juce::Font f (juce::FontOptions (11.0f, juce::Font::bold));
    f.setExtraKerningFactor (0.14f);
    g.setFont (f);
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.drawText (text.toUpperCase(), area.translated (0, 1), just);
    g.setColour (P::brass);
    g.drawText (text.toUpperCase(), area, just);
}

//==============================================================================
void LiveRigLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& bg,
                                               bool over, bool down)
{
    auto r = button.getLocalBounds().toFloat().reduced (1.5f);
    const float radius = 3.0f;
    const bool toggledOn = button.getToggleState() && button.getClickingTogglesState();
    const bool lit = toggledOn || (bg != findColour (juce::TextButton::buttonColourId) && bg.getAlpha() > 0);
    const auto face = toggledOn ? button.findColour (juce::TextButton::buttonOnColourId) : (lit ? bg : P::plate);

    // Recess the button sits in
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (r.expanded (1.0f), radius + 1.0f);

    if (lit && button.isEnabled())
    {
        g.setColour (face.withAlpha (0.35f)); // backlight bleed
        g.fillRoundedRectangle (r.expanded (2.5f), radius + 2.0f);
    }

    auto top = face.brighter (down ? 0.0f : (over ? 0.25f : 0.15f));
    auto bottom = face.darker (down ? 0.2f : 0.55f);
    if (! button.isEnabled()) { top = top.withMultipliedAlpha (0.45f); bottom = bottom.withMultipliedAlpha (0.45f); }

    const auto pressed = r.translated (0.0f, down ? 1.0f : 0.0f);
    g.setGradientFill (juce::ColourGradient (top, r.getX(), r.getY(), bottom, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (pressed, radius);
    bevel (g, pressed, radius, down);
}

juce::Font LiveRigLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    juce::Font f (juce::FontOptions (juce::jmin (13.0f, (float) h * 0.46f), juce::Font::bold));
    f.setExtraKerningFactor (0.06f);
    return f;
}

void LiveRigLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool down)
{
    g.setFont (getTextButtonFont (button, button.getHeight()));
    auto area = button.getLocalBounds().reduced (6, 0).translated (0, down ? 1 : 0);
    const auto colour = button.isEnabled() ? P::cream : P::cream.withAlpha (0.35f);

    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawFittedText (button.getButtonText(), area.translated (0, 1), juce::Justification::centred, 1);
    g.setColour (colour);
    g.drawFittedText (button.getButtonText(), area, juce::Justification::centred, 1);
}

//==============================================================================
void LiveRigLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    // Indicator lamp in a brass bezel
    const float d = 14.0f;
    auto lamp = juce::Rectangle<float> (4.0f, ((float) b.getHeight() - d) * 0.5f, d, d);
    const bool on = b.getToggleState();

    g.setColour (P::brassDark);
    g.fillEllipse (lamp.expanded (2.0f));
    g.setGradientFill (juce::ColourGradient (P::brass, lamp.getX(), lamp.getY() - 2.0f,
                                             P::brassDark, lamp.getX(), lamp.getBottom() + 2.0f, false));
    g.drawEllipse (lamp.expanded (2.0f), 1.2f);

    if (on)
    {
        g.setColour (P::amber.withAlpha (0.35f));
        g.fillEllipse (lamp.expanded (4.0f));
    }

    g.setGradientFill (juce::ColourGradient (on ? P::amber.brighter (0.5f) : juce::Colour (0xff3a2a18),
                                             lamp.getCentreX(), lamp.getY() + 3.0f,
                                             on ? P::amber.darker (0.4f) : juce::Colour (0xff15100a),
                                             lamp.getCentreX(), lamp.getBottom(), true));
    g.fillEllipse (lamp);
    g.setColour (juce::Colours::white.withAlpha (on ? 0.6f : 0.15f));
    g.fillEllipse (lamp.getX() + 3.5f, lamp.getY() + 2.5f, 4.0f, 3.0f);

    g.setColour (b.isEnabled() ? (over ? juce::Colours::white : P::cream) : P::cream.withAlpha (0.4f));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) d + 12), juce::Justification::centredLeft);
}

//==============================================================================
void LiveRigLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool down,
                                       int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.0f);
    const float radius = 3.0f;

    g.setColour (juce::Colour (0xff0e0c0a));
    g.fillRoundedRectangle (r, radius);
    bevel (g, r, radius, true);
    if (box.hasKeyboardFocus (true) || down)
    {
        g.setColour (P::brass.withAlpha (0.5f));
        g.drawRoundedRectangle (r.reduced (1.0f), radius, 1.0f);
    }

    // Brass chevron
    const float cx = (float) width - 14.0f, cy = (float) height * 0.5f;
    juce::Path arrow;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.5f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (box.isEnabled() ? P::brass : P::brass.withAlpha (0.3f));
    g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font LiveRigLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return juce::FontOptions (juce::jmin (14.0f, (float) box.getHeight() * 0.55f));
}

void LiveRigLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 1, box.getWidth() - 28, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void LiveRigLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (P::brassDark);
    g.drawRect (0, 0, width, height);
}

//==============================================================================
void LiveRigLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                           float, float, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style == juce::Slider::LinearBar || style == juce::Slider::LinearBarVertical)
    {
        // Transport position bar: recessed slot with an amber fill
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        g.setColour (juce::Colour (0xff0e0c0a));
        g.fillRect (r);
        g.setColour (P::amber.withAlpha (0.35f));
        g.fillRect (r.withRight (sliderPos));
        bevel (g, r, 2.0f, true);
        return;
    }

    const bool horizontal = slider.isHorizontal();
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);

    // Recessed slot
    const float slot = 4.0f;
    auto groove = horizontal ? bounds.withSizeKeepingCentre (bounds.getWidth(), slot)
                             : bounds.withSizeKeepingCentre (slot, bounds.getHeight());
    g.setColour (juce::Colour (0xff060505));
    g.fillRoundedRectangle (groove, 1.5f);
    bevel (g, groove.expanded (1.0f), 2.0f, true);

    // Scale ticks
    g.setColour (P::creamDim.withAlpha (0.25f));
    for (int i = 0; i <= 10; ++i)
    {
        const float t = (float) i / 10.0f;
        if (horizontal)
            g.drawVerticalLine ((int) (bounds.getX() + t * bounds.getWidth()), groove.getY() - 5.0f, groove.getY() - 2.0f);
        else
            g.drawHorizontalLine ((int) (bounds.getY() + t * bounds.getHeight()), groove.getX() - 5.0f, groove.getX() - 2.0f);
    }

    // Metal fader cap
    auto cap = horizontal
        ? juce::Rectangle<float> (9.0f, juce::jmin (bounds.getHeight() - 2.0f, 18.0f)).withCentre ({ sliderPos, bounds.getCentreY() })
        : juce::Rectangle<float> (juce::jmin (26.0f, bounds.getWidth() * 0.9f), 12.0f).withCentre ({ bounds.getCentreX(), sliderPos });

    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (cap.translated (0.0f, 1.5f), 2.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd8d2c6), cap.getX(), cap.getY(),
                                             juce::Colour (0xff6e685e), cap.getX(), cap.getBottom(), false));
    g.fillRoundedRectangle (cap, 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.8f)); // centre line
    if (horizontal) g.drawVerticalLine ((int) cap.getCentreX(), cap.getY() + 2.0f, cap.getBottom() - 2.0f);
    else            g.drawHorizontalLine ((int) cap.getCentreY(), cap.getX() + 2.0f, cap.getRight() - 2.0f);
}

void LiveRigLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                           float startAngle, float endAngle, juce::Slider&)
{
    const float d = (float) juce::jmin (width, height) - 4.0f;
    auto r = juce::Rectangle<float> (d, d).withCentre ({ (float) x + (float) width * 0.5f, (float) y + (float) height * 0.5f });

    // Brass skirt
    g.setGradientFill (juce::ColourGradient (P::brass, r.getX(), r.getY(), P::brassDark, r.getRight(), r.getBottom(), false));
    g.fillEllipse (r);
    // Black knob
    auto knob = r.reduced (d * 0.14f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3632), knob.getX(), knob.getY(),
                                             juce::Colour (0xff0b0a09), knob.getRight(), knob.getBottom(), false));
    g.fillEllipse (knob);

    // Cream pointer
    const float angle = startAngle + pos * (endAngle - startAngle);
    const auto c = r.getCentre();
    const float len = knob.getWidth() * 0.45f;
    g.setColour (P::cream);
    g.drawLine (c.x, c.y, c.x + std::sin (angle) * len, c.y - std::cos (angle) * len, 2.0f);
}

//==============================================================================
void LiveRigLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                        bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    juce::Rectangle<float> thumb = vertical
        ? juce::Rectangle<float> ((float) x + (float) width * 0.3f, (float) thumbStart, (float) width * 0.4f, (float) thumbSize)
        : juce::Rectangle<float> ((float) thumbStart, (float) y + (float) height * 0.3f, (float) thumbSize, (float) height * 0.4f);

    g.setColour (P::brass.withAlpha (down ? 0.9f : over ? 0.7f : 0.45f));
    g.fillRoundedRectangle (thumb, 2.0f);
}

//==============================================================================
void LiveRigLookAndFeel::drawTabButton (juce::TabBarButton& button, juce::Graphics& g, bool over, bool)
{
    auto r = button.getLocalBounds().toFloat().reduced (2.0f, 3.0f);
    const bool front = button.isFrontTab();

    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (r.expanded (1.0f), 3.0f);
    g.setGradientFill (juce::ColourGradient (front ? P::cream : P::plate.brighter (over ? 0.2f : 0.1f), r.getX(), r.getY(),
                                             front ? P::creamDim : P::plateDark, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 3.0f);
    bevel (g, r, 3.0f, false);

    juce::Font f (juce::FontOptions (12.0f, juce::Font::bold));
    f.setExtraKerningFactor (0.12f);
    g.setFont (f);
    g.setColour (front ? juce::Colour (0xff201a14) : P::cream.withAlpha (0.8f));
    g.drawText (button.getButtonText().toUpperCase(), r, juce::Justification::centred);
}

//==============================================================================
void LiveRigLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    // Amber display window
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.0f);
    g.setColour (juce::Colour (0xff0b0906));
    g.fillRoundedRectangle (r, 3.0f);

    juce::ColourGradient glow (P::amber.withAlpha (0.06f), r.getCentreX(), r.getCentreY(),
                               P::amber.withAlpha (0.0f), r.getRight(), r.getCentreY(), true);
    g.setGradientFill (glow);
    g.fillRoundedRectangle (r, 3.0f);

    g.setColour (juce::Colours::black.withAlpha (0.2f));
    for (int yy = 2; yy < height; yy += 2)
        g.drawHorizontalLine (yy, r.getX() + 3.0f, r.getRight() - 3.0f);
}

void LiveRigLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    bevel (g, juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height), 3.0f, true);
}

} // namespace liverig
