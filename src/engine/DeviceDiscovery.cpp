#include "DeviceDiscovery.h"

#include <cmath>

namespace liverig
{

bool DeviceCapabilities::supportsSampleRate (double sr) const noexcept
{
    for (auto r : sampleRates)
        if (std::abs (r - sr) < 0.5)
            return true;
    return false;
}

namespace discovery
{

bool isLikelyQu32 (const juce::String& deviceName)
{
    // Normalise: lower case, drop spaces, hyphens, underscores, dots.
    const auto n = deviceName.toLowerCase().removeCharacters (" -_.");

    const int pos = n.indexOf ("qu32");
    if (pos < 0)
        return false;

    // Reject e.g. "qu320" (a different number).
    const int after = pos + 4;
    return after >= n.length() || ! juce::CharacterFunctions::isDigit (n[after]);
}

bool isLikelyAllenHeathQu (const juce::String& deviceName)
{
    if (isLikelyQu32 (deviceName))
        return true;

    const auto n = deviceName.toLowerCase();
    const auto compact = n.removeCharacters (" -_.&");

    // Model names: Qu-16, Qu-24, Qu-32, Qu-SB, Qu-Pac (optionally followed by more words).
    for (auto* model : { "qu16", "qu24", "qu32", "qusb", "qupac" })
        if (compact.startsWith (model) || compact.contains ("allenheath" + juce::String (model)))
            return true;

    // Driver names: "Allen & Heath Qu USB ASIO", "Qu ASIO" ...
    const bool allenHeath = compact.contains ("allenheath");
    const bool quWord = n.startsWith ("qu ") || n.contains (" qu ") || n.endsWith (" qu");
    return (allenHeath && quWord) || (quWord && n.contains ("asio"));
}

juce::String preferredDeviceType (const juce::StringArray& availableTypes)
{
    for (auto* preferred : { "ASIO", "CoreAudio" })
        if (availableTypes.contains (preferred))
            return preferred;
    return availableTypes.isEmpty() ? juce::String() : availableTypes[0];
}

juce::AudioIODeviceType* findType (juce::AudioDeviceManager& dm, const juce::String& typeName)
{
    for (auto* t : dm.getAvailableDeviceTypes())
        if (t->getTypeName() == typeName)
            return t;
    return nullptr;
}

std::optional<DeviceCapabilities> query (juce::AudioIODeviceType& type,
                                         const juce::String& inputDevice,
                                         const juce::String& outputDevice,
                                         juce::String& error)
{
    std::unique_ptr<juce::AudioIODevice> device (type.createDevice (outputDevice, inputDevice));

    if (device == nullptr)
    {
        error = "Could not create device (input '" + inputDevice + "', output '" + outputDevice + "')";
        return std::nullopt;
    }

    auto caps = fromOpenDevice (*device);
    caps.typeName = type.getTypeName();
    caps.inputDevice = inputDevice;
    caps.outputDevice = outputDevice;
    return caps;
}

DeviceCapabilities fromOpenDevice (juce::AudioIODevice& device)
{
    DeviceCapabilities caps;
    caps.typeName = device.getTypeName();
    caps.inputDevice = device.getName();
    caps.outputDevice = device.getName();
    caps.inputChannelNames = device.getInputChannelNames();
    caps.outputChannelNames = device.getOutputChannelNames();
    caps.sampleRates = device.getAvailableSampleRates();
    caps.bufferSizes = device.getAvailableBufferSizes();
    caps.defaultBufferSize = device.getDefaultBufferSize();
    return caps;
}

juce::String describe (const DeviceCapabilities& caps)
{
    juce::StringArray rates, sizes;
    for (auto r : caps.sampleRates) rates.add (juce::String ((int) std::lround (r)));
    for (auto s : caps.bufferSizes) sizes.add (juce::String (s));

    juce::String s;
    s << "type=" << caps.typeName
      << " in='" << caps.inputDevice << "' (" << caps.numInputs() << " ch)"
      << " out='" << caps.outputDevice << "' (" << caps.numOutputs() << " ch)\n"
      << "  sample rates: " << rates.joinIntoString (", ") << "\n"
      << "  buffer sizes: " << sizes.joinIntoString (", ")
      << " (default " << caps.defaultBufferSize << ")";
    return s;
}

} // namespace discovery
} // namespace liverig
