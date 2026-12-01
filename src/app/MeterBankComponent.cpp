#include "MeterBankComponent.h"
#include "LiveRigLookAndFeel.h"

namespace liverig
{

MeterBankComponent::MeterBankComponent (MeterBank& bankToShow, juce::String titleText)
    : bank (bankToShow), title (std::move (titleText))
{
    setOpaque (false);
    startTimerHz (30);
}

void MeterBankComponent::setNumChannels (int n)
{
    n = juce::jlimit (0, kMaxChannels, n);
    if (n == numChannels) return;

    numChannels = n;
    for (auto& b : ballistics) b.reset();
    repaint();
}

juce::Rectangle<float> MeterBankComponent::channelArea (int ch) const
{
    auto area = getLocalBounds().toFloat().withTrimmedTop ((float) kTitleHeight + 6.0f).reduced (12.0f, 8.0f);
    const float w = area.getWidth() / (float) juce::jmax (1, numChannels);
    return { area.getX() + w * (float) ch, area.getY(), w, area.getHeight() };
}

void MeterBankComponent::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const float dt = lastUpdate > 0.0 ? (float) (now - lastUpdate) : 0.0f;
    lastUpdate = now;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto r = bank.consume (ch);
        ballistics[(size_t) ch].update (r.peak, dt);
        clipped[(size_t) ch] = r.clipped;
    }

    repaint();
}

void MeterBankComponent::paint (juce::Graphics& g)
{
    using P = LiveRigLookAndFeel::Palette;

    LiveRigLookAndFeel::drawGlassPanel (g, getLocalBounds().toFloat().reduced (2.0f), 14.0f);
    LiveRigLookAndFeel::drawEngravedLabel (g, title + (numChannels == 0 ? "   no device" : "   " + juce::String (numChannels) + " ch  -60 / 0 dBFS"),
                                           getLocalBounds().removeFromTop (kTitleHeight + 4).reduced (14, 0).withTrimmedTop (4));

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto cell = channelArea (ch).reduced (juce::jmin (3.0f, channelArea (ch).getWidth() * 0.12f), 0.0f);
        auto lamp = cell.removeFromTop ((float) kLampHeight);
        auto label = cell.removeFromBottom ((float) kLabelHeight);
        auto tube = cell.reduced (0.0f, 3.0f);

        // Clip lamp: vintage red jewel
        auto jewel = lamp.withSizeKeepingCentre (juce::jmin (lamp.getWidth(), 9.0f), 7.0f);
        if (clipped[(size_t) ch])
        {
            juce::Path jp; jp.addRoundedRectangle (jewel, 2.0f);
            juce::DropShadow (P::ledRed, 8, {}).drawForPath (g, jp);
        }
        g.setColour (clipped[(size_t) ch] ? P::ledRed : juce::Colour (0xff3b1712));
        g.fillRoundedRectangle (jewel, 2.0f);

        // Glass tube
        const float radius = juce::jmin (4.0f, tube.getWidth() * 0.3f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (tube, radius);

        const auto& b = ballistics[(size_t) ch];
        const float level = meter::dbToProportion (b.getLevelDb(), kMinDb);
        const float peak = meter::dbToProportion (b.getPeakHoldDb(), kMinDb);

        // LED segments (2 dB each over 60 dB = 30 segments)
        constexpr int kSegments = 30;
        auto inner = tube.reduced (juce::jmax (1.0f, tube.getWidth() * 0.15f), 2.0f);
        const float segH = inner.getHeight() / (float) kSegments;

        for (int i = 0; i < kSegments; ++i)
        {
            const float segTopProp = (float) (i + 1) / (float) kSegments;
            const float segDb = kMinDb + segTopProp * -kMinDb;
            const auto colour = segDb > -6.0f ? P::ledRed : segDb > -18.0f ? P::ledAmber : P::ledGreen;
            const bool lit = level >= (float) i / (float) kSegments + 0.5f / (float) kSegments;
            auto seg = juce::Rectangle<float> (inner.getX(), inner.getBottom() - segH * (float) (i + 1),
                                               inner.getWidth(), segH).reduced (0.0f, segH * 0.18f);
            g.setColour (lit ? colour : colour.withAlpha (0.10f));
            g.fillRect (seg);
        }

        // Peak-hold line (cream)
        if (peak > 0.0f)
        {
            const float y = inner.getBottom() - inner.getHeight() * peak;
            g.setColour (P::cream.withAlpha (0.9f));
            g.fillRect (inner.getX(), y - 1.0f, inner.getWidth(), 1.5f);
        }

        // Glass highlight on the tube's left edge
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.22f), tube.getX(), tube.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), tube.getCentreX(), tube.getY(), false));
        g.fillRoundedRectangle (tube.withWidth (tube.getWidth() * 0.5f), radius);
        g.setColour (juce::Colours::white.withAlpha (0.14f));
        g.drawRoundedRectangle (tube, radius, 0.8f);

        g.setColour (P::creamDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (juce::String (ch + 1), label, juce::Justification::centred);
    }
}

void MeterBankComponent::mouseDown (const juce::MouseEvent& e)
{
    for (int ch = 0; ch < numChannels; ++ch)
    {
        if (channelArea (ch).contains (e.position))
        {
            bank.resetClip (ch);
            clipped[(size_t) ch] = false;
            repaint();
            return;
        }
    }
}

} // namespace liverig
