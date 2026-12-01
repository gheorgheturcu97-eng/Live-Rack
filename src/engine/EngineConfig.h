#pragma once

#include "EngineTypes.h"

#include <juce_core/juce_core.h>

#include <optional>

namespace liverig
{

/** The audio device configuration the user chose. Opening a device always
    uses exactly these values; if the device can't honour them, the open
    fails with an explanation rather than silently substituting something. */
struct EngineConfig
{
    juce::String deviceType;    ///< e.g. "CoreAudio"
    juce::String inputDevice;   ///< empty = no input device
    juce::String outputDevice;  ///< empty = no output device
    double sampleRate = kDefaultSampleRate;
    int bufferSize = kDefaultBufferSize;

    /** If true the engine reopens the SAME device automatically when it
        reappears after being lost. It never switches to a different device. */
    bool autoReconnectSameDevice = true;

    /** If true the outputs start muted every time a device is opened. */
    bool startMuted = true;

    /** Basic sanity checks that don't need the device. */
    juce::Result validate() const;

    juce::var toVar() const;
    static std::optional<EngineConfig> fromVar (const juce::var& v, juce::String& error);

    bool operator== (const EngineConfig&) const = default;
};

/** Buffer sizes the project supports as named operating points. */
inline constexpr int kSupportedBufferSizes[] = { 32, 64, 128, 256, 512, 1024 };

bool isSupportedBufferSize (int bufferSize) noexcept;

} // namespace liverig
