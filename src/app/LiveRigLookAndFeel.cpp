#include "LiveRigLookAndFeel.h"

namespace liverig
{

using P = LiveRigLookAndFeel::Palette;

LiveRigLookAndFeel::LiveRigLookAndFeel()
{
    setColourScheme (getDarkColourScheme());

    setColour (juce::ResizableWindow::backgroundColourId, P::bgBottom);
    setColour (juce::Label::textColourId, P::cream);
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
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xf01c1713));
    setColour (juce::PopupMenu::textColourId, P::cream);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, P::brass.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::ScrollBar::thumbColourId, P::brass.withAlpha (0.6f));
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xf01c1713));
    setColour (juce::TooltipWindow::textColourId, P::cream);
    setColour (juce::TooltipWindow::outlineColourId, P::brass.withAlpha (0.5f));
}

//==============================================================================
void LiveRigLookAndFeel::drawBackground (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto r = area.toFloat();

    // Warm walnut-to-charcoal base.
    g.setGradientFill (juce::ColourGradient (P::bgTop, r.getX(), r.getY(), P::bgBottom, r.getX(), r.getBottom(), false));
    g.fillRect (r);

    // Soft coloured light blobs behind the glass (what the glass "refracts").
    auto blob = [&g] (juce::Point<float> c, float radius, juce::Colour col)
    {
        juce::ColourGradient grad (col, c.x, c.y, col.withAlpha (0.0f), c.x + radius, c.y, true);
        g.setGradientFill (grad);
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
    };
    blob ({ r.getWidth() * 0.15f, r.getHeight() * 0.10f }, r.getWidth() * 0.35f, P::brass.withAlpha (0.18f));
    blob ({ r.getWidth() * 0.85f, r.getHeight() * 0.30f }, r.getWidth() * 0.30f, juce::Colour (0xff5d8aa8).withAlpha (0.12f));
    blob ({ r.getWidth() * 0.45f, r.getHeight() * 0.95f }, r.getWidth() * 0.40f, P::amber.withAlpha (0.08f));

    // Fine brushed grain (vintage faceplate feel). Deterministic, cheap.
    g.setColour (juce::Colours::white.withAlpha (0.012f));
    for (int y = area.getY(); y < area.getBottom(); y += 3)
        g.drawHorizontalLine (y, r.getX(), r.getRight());
}

void LiveRigLookAndFeel::drawGlassPanel (juce::Graphics& g, juce::Rectangle<float> r, float radius,
                                         juce::Colour tint, float strength)
{
    // Drop shadow
    {
        juce::Path shadowPath;
        shadowPath.addRoundedRectangle (r.translated (0.0f, 3.0f), radius);
        juce::DropShadow (juce::Colours::black.withAlpha (0.45f * strength), 14, {}).drawForPath (g, shadowPath);
    }

    juce::Path body;
    body.addRoundedRectangle (r, radius);

    // Frosted body: slightly lighter at the top, tinted.
    g.setGradientFill (juce::ColourGradient (tint.withAlpha (0.11f * strength), r.getX(), r.getY(),
                                             tint.withAlpha (0.04f * strength), r.getX(), r.getBottom(), false));
    g.fillPath (body);

    // Specular highlight across the top third.
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (body);
        auto top = r.withHeight (juce::jmin (r.getHeight() * 0.45f, 60.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.16f * strength), top.getX(), top.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), top.getX(), top.getBottom(), false));
        g.fillRect (top);
    }

    // Rim: bright top edge, darker bottom edge.
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.38f * strength), r.getX(), r.getY(),
                                             juce::Colours::white.withAlpha (0.06f * strength), r.getX(), r.getBottom(), false));
    g.strokePath (body, juce::PathStrokeType (1.0f));
}

void LiveRigLookAndFeel::drawEngravedLabel (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area,
                                            juce::Justification just)
{
    juce::Font f (juce::FontOptions (11.0f, juce::Font::bold));
    f.setExtraKerningFactor (0.12f);
    g.setFont (f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawText (text.toUpperCase(), area.translated (0, 1), just);
    g.setColour (P::brass);
    g.drawText (text.toUpperCase(), area, just);
}

//==============================================================================
void LiveRigLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& bg,
                                               bool over, bool down)
{
    auto r = button.getLocalBounds().toFloat().reduced (1.5f);
    const float radius = r.getHeight() * 0.5f; // capsule, like glass controls

    // A colour set on the button (mute: red/green) tints the glass and glows.
    const bool coloured = bg != findColour (juce::TextButton::buttonColourId) && bg.getAlpha() > 0;
    const auto tint = coloured ? bg : juce::Colours::white;

    if (coloured)
    {
        juce::Path glow;
        glow.addRoundedRectangle (r, radius);
        juce::DropShadow (bg.withAlpha (button.isEnabled() ? 0.55f : 0.2f), 18, {}).drawForPath (g, glow);
    }

    juce::Path body;
    body.addRoundedRectangle (r, radius);

    float a = coloured ? 0.75f : 0.10f;
    if (over) a += 0.05f;
    if (down) a += 0.08f;
    if (! button.isEnabled()) a *= 0.4f;

    g.setGradientFill (juce::ColourGradient (tint.withAlpha (a).brighter (0.15f), r.getX(), r.getY(),
                                             tint.withAlpha (a * 0.6f).darker (0.3f), r.getX(), r.getBottom(), false));
    g.fillPath (body);

    // Specular highlight on the upper half.
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (body);
        auto top = r.withHeight (r.getHeight() * 0.5f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (down ? 0.10f : 0.28f), top.getX(), top.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), top.getX(), top.getBottom(), false));
        g.fillRect (top);
    }

    g.setColour ((coloured ? tint.brighter (0.6f) : P::brass).withAlpha (button.isEnabled() ? 0.55f : 0.2f));
    g.strokePath (body, juce::PathStrokeType (1.0f));
}

juce::Font LiveRigLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    juce::Font f (juce::FontOptions (juce::jmin (14.0f, (float) h * 0.48f), juce::Font::bold));
    f.setExtraKerningFactor (0.04f);
    return f;
}

void LiveRigLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool down)
{
    g.setFont (getTextButtonFont (button, button.getHeight()));
    auto area = button.getLocalBounds().reduced (8, 0).translated (0, down ? 1 : 0);
    const auto colour = button.isEnabled() ? P::cream : P::cream.withAlpha (0.35f);

    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawFittedText (button.getButtonText(), area.translated (0, 1), juce::Justification::centred, 1);
    g.setColour (colour);
    g.drawFittedText (button.getButtonText(), area, juce::Justification::centred, 1);
}

//==============================================================================
void LiveRigLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    // Vintage indicator lamp in a brass bezel.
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
        juce::Path p;
        p.addEllipse (lamp);
        juce::DropShadow (P::amber.withAlpha (0.8f), 10, {}).drawForPath (g, p);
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
    const float radius = juce::jmin (10.0f, r.getHeight() * 0.5f);

    juce::Path body;
    body.addRoundedRectangle (r, radius);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.35f), r.getX(), r.getY(),
                                             juce::Colours::black.withAlpha (0.15f), r.getX(), r.getBottom(), false));
    g.fillPath (body);

    // Inset glass: dark top shadow, light bottom rim.
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.5f), r.getX(), r.getY(),
                                             juce::Colours::white.withAlpha (0.22f), r.getX(), r.getBottom(), false));
    g.strokePath (body, juce::PathStrokeType (box.hasKeyboardFocus (true) || down ? 1.5f : 1.0f));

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
    g.setColour (P::brass.withAlpha (0.35f));
    g.drawRect (0, 0, width, height);
}

//==============================================================================
void LiveRigLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                        bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    juce::Rectangle<float> thumb = vertical
        ? juce::Rectangle<float> ((float) x + (float) width * 0.3f, (float) thumbStart, (float) width * 0.4f, (float) thumbSize)
        : juce::Rectangle<float> ((float) thumbStart, (float) y + (float) height * 0.3f, (float) thumbSize, (float) height * 0.4f);

    g.setColour (P::brass.withAlpha (down ? 0.9f : over ? 0.7f : 0.45f));
    g.fillRoundedRectangle (thumb, juce::jmin (thumb.getWidth(), thumb.getHeight()) * 0.5f);
}

//==============================================================================
void LiveRigLookAndFeel::drawTabButton (juce::TabBarButton& button, juce::Graphics& g, bool over, bool)
{
    auto r = button.getLocalBounds().toFloat().reduced (3.0f, 3.0f);
    const bool front = button.isFrontTab();
    juce::Path body;
    body.addRoundedRectangle (r, r.getHeight() * 0.5f);

    g.setColour ((front ? P::brass.withAlpha (0.45f) : juce::Colours::white.withAlpha (over ? 0.10f : 0.05f)));
    g.fillPath (body);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (body);
        auto top = r.withHeight (r.getHeight() * 0.5f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (front ? 0.3f : 0.12f), top.getX(), top.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), top.getX(), top.getBottom(), false));
        g.fillRect (top);
    }
    g.setColour (P::brass.withAlpha (front ? 0.8f : 0.3f));
    g.strokePath (body, juce::PathStrokeType (1.0f));

    juce::Font f (juce::FontOptions (12.0f, juce::Font::bold));
    f.setExtraKerningFactor (0.1f);
    g.setFont (f);
    g.setColour (front ? juce::Colours::white : P::cream.withAlpha (0.75f));
    g.drawText (button.getButtonText().toUpperCase(), r, juce::Justification::centred);
}

//==============================================================================
void LiveRigLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    // Vintage amber display behind dark smoked glass.
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.0f);
    g.setColour (juce::Colour (0xd00a0806));
    g.fillRoundedRectangle (r, 10.0f);

    juce::ColourGradient glow (P::amber.withAlpha (0.07f), r.getCentreX(), r.getCentreY(),
                               P::amber.withAlpha (0.0f), r.getRight(), r.getCentreY(), true);
    g.setGradientFill (glow);
    g.fillRoundedRectangle (r, 10.0f);

    // Faint scanlines
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    for (int yy = 2; yy < height; yy += 2)
        g.drawHorizontalLine (yy, r.getX() + 4.0f, r.getRight() - 4.0f);
}

void LiveRigLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.7f), r.getX(), r.getY(),
                                             juce::Colours::white.withAlpha (0.2f), r.getX(), r.getBottom(), false));
    g.drawRoundedRectangle (r, 10.0f, 1.2f);
}

} // namespace liverig
