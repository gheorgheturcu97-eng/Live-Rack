#pragma once

#include "EngineTypes.h"

#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace liverig
{

/** One hosted plugin in a channel's chain.

    Ownership: shared between the control-side model (ChannelFxRack) and the
    immutable ChainSnapshots used by the audio thread. The last reference is
    always released on the message thread (snapshots are freed by
    RtExchange::collectGarbage there), so a plugin is never destroyed on the
    audio thread. */
struct PluginSlot
{
    PluginSlot (std::unique_ptr<juce::AudioPluginInstance> instance, int channelsUsed)
        : plugin (std::move (instance)), numChannels (channelsUsed) {}

    std::unique_ptr<juce::AudioPluginInstance> plugin;

    /** 1 = mono in/out. 2 = stereo in/out: the mono channel feeds both inputs
        and the two outputs are averaged back to mono. */
    int numChannels = 1;

    /** Toggled live from the UI; read by the audio thread. */
    std::atomic<bool> bypassed { false };
};

using SlotPtr = std::shared_ptr<PluginSlot>;

/** Immutable per-input-channel plugin chains, as seen by the audio thread. */
struct ChainSnapshot
{
    std::array<std::vector<SlotPtr>, kMaxChannels> chains;
};

} // namespace liverig
