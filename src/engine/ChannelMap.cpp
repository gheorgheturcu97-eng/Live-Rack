#include "ChannelMap.h"

namespace liverig
{

static bool inRange (int index) noexcept { return index >= 0 && index < kMaxChannels; }

ChannelMap::ChannelMap() noexcept
{
    sources.fill (static_cast<std::int16_t> (kUnmapped));
}

ChannelMap ChannelMap::identity (int numChannels) noexcept
{
    ChannelMap m;
    numChannels = juce::jlimit (0, kMaxChannels, numChannels);

    for (int i = 0; i < numChannels; ++i)
        m.sources[(size_t) i] = static_cast<std::int16_t> (i);

    return m;
}

ChannelMap ChannelMap::splitInputsToOutputs (int firstInput, int firstOutput, int count) noexcept
{
    ChannelMap m;
    for (int k = 0; k < count; ++k)
        if (! m.setSource (firstOutput + k, firstInput + k))
            break;
    return m;
}

bool ChannelMap::setSource (int outputChannel, int inputChannel) noexcept
{
    if (! inRange (outputChannel))
        return false;

    if (inputChannel != kUnmapped && ! inRange (inputChannel))
        return false;

    sources[(size_t) outputChannel] = static_cast<std::int16_t> (inputChannel);
    return true;
}

int ChannelMap::getSource (int outputChannel) const noexcept
{
    return inRange (outputChannel) ? sources[(size_t) outputChannel] : kUnmapped;
}

void ChannelMap::clear() noexcept
{
    sources.fill (static_cast<std::int16_t> (kUnmapped));
}

int ChannelMap::getFirstOutputFor (int inputChannel) const noexcept
{
    if (! inRange (inputChannel))
        return kUnmapped;

    for (int out = 0; out < kMaxChannels; ++out)
        if (sources[(size_t) out] == inputChannel)
            return out;

    return kUnmapped;
}

bool ChannelMap::sendInputTo (int inputChannel, int outputChannel) noexcept
{
    if (! inRange (inputChannel) || (outputChannel != kUnmapped && ! inRange (outputChannel)))
        return false;

    for (auto& s : sources)
        if (s == inputChannel)
            s = static_cast<std::int16_t> (kUnmapped);

    if (outputChannel != kUnmapped)
        sources[(size_t) outputChannel] = static_cast<std::int16_t> (inputChannel);

    return true;
}

int ChannelMap::getNumRoutedOutputs() const noexcept
{
    int n = 0;
    for (auto s : sources)
        if (s != kUnmapped)
            ++n;
    return n;
}

juce::StringArray ChannelMap::validateAgainst (int numDeviceInputs, int numDeviceOutputs) const
{
    juce::StringArray problems;

    for (int out = 0; out < kMaxChannels; ++out)
    {
        const int in = sources[(size_t) out];
        if (in == kUnmapped)
            continue;

        if (out >= numDeviceOutputs)
            problems.add ("Output " + juce::String (out + 1) + " is routed but the device has only "
                          + juce::String (numDeviceOutputs) + " outputs");

        if (in >= numDeviceInputs)
            problems.add ("Output " + juce::String (out + 1) + " takes input " + juce::String (in + 1)
                          + " but the device has only " + juce::String (numDeviceInputs) + " inputs");
    }

    return problems;
}

juce::var ChannelMap::toVar() const
{
    juce::Array<juce::var> routes;

    for (int out = 0; out < kMaxChannels; ++out)
    {
        const int in = sources[(size_t) out];
        if (in == kUnmapped)
            continue;

        auto* r = new juce::DynamicObject();
        r->setProperty ("output", out);
        r->setProperty ("input", in);
        routes.add (juce::var (r));
    }

    auto* obj = new juce::DynamicObject();
    obj->setProperty ("routes", routes);
    return juce::var (obj);
}

std::optional<ChannelMap> ChannelMap::fromVar (const juce::var& v, juce::String& error)
{
    const auto* routes = v.getProperty ("routes", juce::var()).getArray();
    if (routes == nullptr)
    {
        error = "routing: missing 'routes' array";
        return std::nullopt;
    }

    ChannelMap m;
    for (const auto& r : *routes)
    {
        if (! r.hasProperty ("output") || ! r.hasProperty ("input"))
        {
            error = "routing: each route needs 'output' and 'input'";
            return std::nullopt;
        }

        const int out = (int) r["output"];
        const int in  = (int) r["input"];

        if (! m.setSource (out, in))
        {
            error = "routing: route " + juce::String (out) + " <- " + juce::String (in) + " is out of range";
            return std::nullopt;
        }
    }

    return m;
}

} // namespace liverig
