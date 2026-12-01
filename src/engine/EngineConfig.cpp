#include "EngineConfig.h"

#include <algorithm>
#include <iterator>

namespace liverig
{

bool isSupportedBufferSize (int bufferSize) noexcept
{
    return std::find (std::begin (kSupportedBufferSizes), std::end (kSupportedBufferSizes), bufferSize)
           != std::end (kSupportedBufferSizes);
}

juce::Result EngineConfig::validate() const
{
    if (deviceType.isEmpty())
        return juce::Result::fail ("No device type selected");

    if (inputDevice.isEmpty() && outputDevice.isEmpty())
        return juce::Result::fail ("No input or output device selected");

    if (! (sampleRate >= 8000.0 && sampleRate <= 384000.0))
        return juce::Result::fail ("Sample rate " + juce::String (sampleRate) + " Hz is out of range");

    if (! isSupportedBufferSize (bufferSize))
        return juce::Result::fail ("Buffer size " + juce::String (bufferSize)
                                   + " is not one of 32, 64, 128, 256, 512, 1024");

    return juce::Result::ok();
}

juce::var EngineConfig::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("deviceType", deviceType);
    o->setProperty ("inputDevice", inputDevice);
    o->setProperty ("outputDevice", outputDevice);
    o->setProperty ("sampleRate", sampleRate);
    o->setProperty ("bufferSize", bufferSize);
    o->setProperty ("autoReconnectSameDevice", autoReconnectSameDevice);
    o->setProperty ("startMuted", startMuted);
    return juce::var (o);
}

std::optional<EngineConfig> EngineConfig::fromVar (const juce::var& v, juce::String& error)
{
    if (! v.isObject())
    {
        error = "engine: expected an object";
        return std::nullopt;
    }

    for (auto* key : { "deviceType", "sampleRate", "bufferSize" })
    {
        if (! v.hasProperty (key))
        {
            error = juce::String ("engine: missing '") + key + "'";
            return std::nullopt;
        }
    }

    EngineConfig c;
    c.deviceType   = v["deviceType"].toString();
    c.inputDevice  = v.getProperty ("inputDevice", "").toString();
    c.outputDevice = v.getProperty ("outputDevice", "").toString();
    c.sampleRate   = (double) v["sampleRate"];
    c.bufferSize   = (int) v["bufferSize"];
    c.autoReconnectSameDevice = (bool) v.getProperty ("autoReconnectSameDevice", true);
    c.startMuted   = (bool) v.getProperty ("startMuted", true);

    if (auto r = c.validate(); r.failed())
    {
        error = "engine: " + r.getErrorMessage();
        return std::nullopt;
    }

    return c;
}

} // namespace liverig
