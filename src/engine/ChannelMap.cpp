#include "ChannelMap.h"

#include <bit>

namespace liverig
{

static bool inRange (int index) noexcept { return index >= 0 && index < kMaxChannels; }
static std::uint64_t bit (int index) noexcept { return std::uint64_t (1) << (unsigned) index; }

ChannelMap::ChannelMap() noexcept = default;

ChannelMap ChannelMap::identity (int numChannels) noexcept
{
    ChannelMap m;
    numChannels = juce::jlimit (0, kMaxChannels, numChannels);
    for (int i = 0; i < numChannels; ++i)
        m.masks[(size_t) i] = bit (i);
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
    if (! inRange (outputChannel)) return false;
    if (inputChannel != kUnmapped && ! inRange (inputChannel)) return false;

    masks[(size_t) outputChannel] = inputChannel == kUnmapped ? 0 : bit (inputChannel);
    return true;
}

bool ChannelMap::addSource (int outputChannel, int inputChannel) noexcept
{
    if (! inRange (outputChannel) || ! inRange (inputChannel)) return false;
    masks[(size_t) outputChannel] |= bit (inputChannel);
    return true;
}

bool ChannelMap::removeSource (int outputChannel, int inputChannel) noexcept
{
    if (! inRange (outputChannel) || ! inRange (inputChannel)) return false;
    masks[(size_t) outputChannel] &= ~bit (inputChannel);
    return true;
}

int ChannelMap::getSource (int outputChannel) const noexcept
{
    if (! inRange (outputChannel)) return kUnmapped;
    const auto m = masks[(size_t) outputChannel];
    return m == 0 ? kUnmapped : std::countr_zero (m);
}

std::uint64_t ChannelMap::getSourceMask (int outputChannel) const noexcept
{
    return inRange (outputChannel) ? masks[(size_t) outputChannel] : 0;
}

int ChannelMap::getNumSources (int outputChannel) const noexcept
{
    return std::popcount (getSourceMask (outputChannel));
}

void ChannelMap::clear() noexcept
{
    masks.fill (0);
}

int ChannelMap::getFirstOutputFor (int inputChannel) const noexcept
{
    if (! inRange (inputChannel)) return kUnmapped;

    for (int out = 0; out < kMaxChannels; ++out)
        if ((masks[(size_t) out] & bit (inputChannel)) != 0)
            return out;

    return kUnmapped;
}

bool ChannelMap::sendInputTo (int inputChannel, int outputChannel) noexcept
{
    if (! inRange (inputChannel) || (outputChannel != kUnmapped && ! inRange (outputChannel)))
        return false;

    for (auto& m : masks)
        m &= ~bit (inputChannel);

    if (outputChannel != kUnmapped)
        masks[(size_t) outputChannel] |= bit (inputChannel);

    return true;
}

int ChannelMap::getNumRoutedOutputs() const noexcept
{
    int n = 0;
    for (auto m : masks)
        if (m != 0) ++n;
    return n;
}

juce::StringArray ChannelMap::validateAgainst (int numDeviceInputs, int numDeviceOutputs) const
{
    juce::StringArray problems;

    for (int out = 0; out < kMaxChannels; ++out)
    {
        auto m = masks[(size_t) out];
        if (m == 0) continue;

        if (out >= numDeviceOutputs)
            problems.add ("Output " + juce::String (out + 1) + " is routed but the device has only "
                          + juce::String (numDeviceOutputs) + " outputs");

        while (m != 0)
        {
            const int in = std::countr_zero (m);
            m &= m - 1;
            if (in >= numDeviceInputs)
                problems.add ("Output " + juce::String (out + 1) + " takes input " + juce::String (in + 1)
                              + " but the device has only " + juce::String (numDeviceInputs) + " inputs");
        }
    }

    return problems;
}

juce::var ChannelMap::toVar() const
{
    juce::Array<juce::var> routes;

    for (int out = 0; out < kMaxChannels; ++out)
    {
        auto m = masks[(size_t) out];
        while (m != 0)
        {
            const int in = std::countr_zero (m);
            m &= m - 1;
            auto* r = new juce::DynamicObject();
            r->setProperty ("output", out);
            r->setProperty ("input", in);
            routes.add (juce::var (r));
        }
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

        if (! m.addSource (out, in))
        {
            error = "routing: route " + juce::String (out) + " <- " + juce::String (in) + " is out of range";
            return std::nullopt;
        }
    }

    return m;
}

} // namespace liverig
