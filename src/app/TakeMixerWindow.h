#pragma once

#include "recording/TakeMixer.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace liverig
{

/** Window to view, play back and mix one recorded take.

    Playback uses its OWN AudioDeviceManager on a monitoring output the user
    picks (headphones / computer speakers). Allen & Heath Qu devices are not
    offered, so a preview can never reach the PA, and nothing here touches the
    live engine. Fader settings are saved into the take's take.json. */
class TakeMixerWindow final : public juce::DocumentWindow
{
public:
    explicit TakeMixerWindow (const TakeInfo& take);
    ~TakeMixerWindow() override;
    void closeButtonPressed() override { delete this; }

private:
    class Content;
};

} // namespace liverig
