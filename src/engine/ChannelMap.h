#pragma once

#include "EngineTypes.h"

#include <juce_core/juce_core.h>

#include <array>
#include <cstdint>
#include <optional>

namespace liverig
{

/** Output -> input routing table. Each output channel takes its signal from at
    most one input channel, or is silent (kUnmapped).

    Indices are 0-based everywhere in code and in JSON. The UI shows 1-based
    numbers. Plain value type: copied into an immutable snapshot for the audio
    thread (see RtExchange). */
class ChannelMap
{
public:
    static constexpr int kUnmapped = -1;

    ChannelMap() noexcept;

    /** Output n <- input n for n in [0, numChannels).
        WARNING (QU-32): if a mixer channel is sourced from USB and its own
        USB send is patched back to the computer, identity routing closes a
        digital feedback loop. Prefer splitInputsToOutputs(). */
    static ChannelMap identity (int numChannels) noexcept;

    /** Output (firstOutput + k) <- input (firstInput + k), k in [0, count).
        Everything else silent. For the QU-32 the safe layout is
        splitInputsToOutputs (0, 16, 16): USB sends 1-16 come back on USB
        returns 17-32, i.e. mixer channels 17-32 (sourced from USB). */
    static ChannelMap splitInputsToOutputs (int firstInput, int firstOutput, int count) noexcept;

    /** Returns false (and changes nothing) if either index is out of range.
        Pass kUnmapped as input to silence an output. */
    bool setSource (int outputChannel, int inputChannel) noexcept;

    /** kUnmapped if unrouted or out of range. */
    int getSource (int outputChannel) const noexcept;

    void clear() noexcept;

    /** Lowest output fed by this input, or kUnmapped. */
    int getFirstOutputFor (int inputChannel) const noexcept;

    /** Input-centric edit ("send this channel to output N"): removes every
        route from inputChannel, then routes it to outputChannel (kUnmapped =
        send nowhere). Any input previously feeding outputChannel loses it.
        Returns false (map unchanged) if an index is out of range. */
    bool sendInputTo (int inputChannel, int outputChannel) noexcept;

    int getNumRoutedOutputs() const noexcept;

    /** Problems this map would have on a device with the given channel counts.
        Empty array means the map fits the device. Routes that don't fit are
        silent at run time; they are never re-targeted automatically. */
    juce::StringArray validateAgainst (int numDeviceInputs, int numDeviceOutputs) const;

    juce::var toVar() const;
    static std::optional<ChannelMap> fromVar (const juce::var& v, juce::String& error);

    bool operator== (const ChannelMap& other) const noexcept { return sources == other.sources; }
    bool operator!= (const ChannelMap& other) const noexcept { return ! (*this == other); }

private:
    std::array<std::int16_t, kMaxChannels> sources;
};

} // namespace liverig
