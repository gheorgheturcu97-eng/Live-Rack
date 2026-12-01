#pragma once

#include "engine/MeterBank.h"
#include "engine/MeterMath.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

namespace liverig
{

/** Row of vertical meters for one MeterBank. Reads real captured levels from
    the audio thread (never synthesised). Click a channel's clip lamp to reset it. */
class MeterBankComponent final : public juce::Component, private juce::Timer
{
public:
    MeterBankComponent (MeterBank& bankToShow, juce::String titleText);

    void setNumChannels (int n);
    int getNumChannels() const noexcept { return numChannels; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    juce::Rectangle<float> channelArea (int ch) const;

    static constexpr int kTitleHeight = 18, kLampHeight = 10, kLabelHeight = 14;
    static constexpr float kMinDb = -60.0f;

    MeterBank& bank;
    juce::String title;
    int numChannels = 0;
    std::array<meter::Ballistics, kMaxChannels> ballistics;
    std::array<bool, kMaxChannels> clipped {};
    double lastUpdate = 0.0;
};

} // namespace liverig
