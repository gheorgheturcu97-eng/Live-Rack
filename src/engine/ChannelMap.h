#pragma once

#include "EngineTypes.h"

#include <juce_core/juce_core.h>

#include <array>
#include <cstdint>
#include <optional>

namespace liverig
{

/** Output <- inputs routing table. Each output carries the SUM of the input
    channels routed to it (a mix bus), or is silent. Most outputs have one
    source; several sources make a submix (e.g. all vocals on one return).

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

    /** Makes inputChannel the ONLY source of outputChannel (kUnmapped = silence
        the output). Returns false (and changes nothing) if out of range. */
    bool setSource (int outputChannel, int inputChannel) noexcept;

    /** Adds / removes one input to / from an output's mix. */
    bool addSource (int outputChannel, int inputChannel) noexcept;
    bool removeSource (int outputChannel, int inputChannel) noexcept;

    /** Lowest-numbered source of the output; kUnmapped if none / out of range. */
    int getSource (int outputChannel) const noexcept;

    /** Bit i set = input i feeds this output. */
    std::uint64_t getSourceMask (int outputChannel) const noexcept;
    int getNumSources (int outputChannel) const noexcept;

    void clear() noexcept;

    /** Lowest output fed by this input, or kUnmapped. */
    int getFirstOutputFor (int inputChannel) const noexcept;

    /** Input-centric edit ("send this channel to output N"): removes every
        route from inputChannel, then ADDS it to outputChannel's mix
        (kUnmapped = send nowhere). Other inputs already feeding that output
        keep feeding it, so several channels sent to one output are summed.
        Returns false (map unchanged) if an index is out of range. */
    bool sendInputTo (int inputChannel, int outputChannel) noexcept;

    int getNumRoutedOutputs() const noexcept;

    /** Problems this map would have on a device with the given channel counts.
        Empty array means the map fits the device. Routes that don't fit are
        silent at run time; they are never re-targeted automatically. */
    juce::StringArray validateAgainst (int numDeviceInputs, int numDeviceOutputs) const;

    juce::var toVar() const;
    static std::optional<ChannelMap> fromVar (const juce::var& v, juce::String& error);

    bool operator== (const ChannelMap& other) const noexcept { return masks == other.masks; }
    bool operator!= (const ChannelMap& other) const noexcept { return ! (*this == other); }

private:
    static_assert (kMaxChannels <= 64, "source masks are 64-bit");
    std::array<std::uint64_t, kMaxChannels> masks {};
};

} // namespace liverig
