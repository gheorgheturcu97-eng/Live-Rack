#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <optional>

namespace liverig
{

/** What a device reports about itself. Queried on the control thread. */
struct DeviceCapabilities
{
    juce::String typeName;
    juce::String inputDevice;
    juce::String outputDevice;
    juce::StringArray inputChannelNames;
    juce::StringArray outputChannelNames;
    juce::Array<double> sampleRates;
    juce::Array<int> bufferSizes;
    int defaultBufferSize = 0;

    int numInputs() const noexcept  { return inputChannelNames.size(); }
    int numOutputs() const noexcept { return outputChannelNames.size(); }
    bool supportsSampleRate (double sr) const noexcept;
    bool supportsBufferSize (int size) const noexcept { return bufferSizes.contains (size); }
};

namespace discovery
{
    /** True if a Core Audio device name looks like an Allen & Heath Qu-32
        ("Qu-32", "QU 32", "Qu-32 Audio" ...). Does not match Qu-16, Qu-24,
        Qu-SB, Qu-Pac. The exact macOS device name still needs to be confirmed
        on the real hardware. */
    bool isLikelyQu32 (const juce::String& deviceName);

    /** True for names that look like an Allen & Heath Qu-series USB device or
        its Windows ASIO driver (e.g. "Allen & Heath Qu USB ASIO", "Qu-32").
        On Windows the ASIO driver name may not contain the model number, so
        this is the check used for the "mixer detected" indicator there. The
        exact driver name must be confirmed on the real PC. */
    bool isLikelyAllenHeathQu (const juce::String& deviceName);

    /** The device type to preselect for live use on this platform:
        "ASIO" on Windows, "CoreAudio" on macOS, otherwise the first type. */
    juce::String preferredDeviceType (const juce::StringArray& availableTypes);

    juce::AudioIODeviceType* findType (juce::AudioDeviceManager& dm, const juce::String& typeName);

    /** Creates a temporary device object to read its capabilities. Must not be
        used for the device that is currently running (use fromOpenDevice). */
    std::optional<DeviceCapabilities> query (juce::AudioIODeviceType& type,
                                             const juce::String& inputDevice,
                                             const juce::String& outputDevice,
                                             juce::String& error);

    DeviceCapabilities fromOpenDevice (juce::AudioIODevice& device);

    juce::String describe (const DeviceCapabilities& caps);
}

} // namespace liverig
