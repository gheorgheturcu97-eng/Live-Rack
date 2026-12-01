#include "PassthroughProcessor.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace liverig
{

PassthroughProcessor::PassthroughProcessor()
    : routing (std::make_unique<ChannelMap>())
{
    prepare (kDefaultMaxBlockSize);
}

void PassthroughProcessor::prepare (int maxBlockSize)
{
    maxBlockSize = juce::jmax (1, maxBlockSize);

    if (maxBlockSize == scratchBlockSize)
        return;

    scratch.assign ((size_t) maxBlockSize * kMaxChannels, 0.0f);
    scratchBlockSize = maxBlockSize;

    for (int ch = 0; ch < kMaxChannels; ++ch)
        scratchPointers[(size_t) ch] = scratch.data() + (size_t) ch * (size_t) maxBlockSize;
}

void PassthroughProcessor::setRouting (const ChannelMap& map)
{
    controlCopy = map;
    routing.publish (std::make_unique<ChannelMap> (map));
}

bool PassthroughProcessor::buffersAlias (const float* const* inputs, int numInputs,
                                         float* const* outputs, int numOutputs) const noexcept
{
    for (int o = 0; o < numOutputs; ++o)
        for (int i = 0; i < numInputs; ++i)
            if (outputs[o] != nullptr && outputs[o] == inputs[i])
                return true;
    return false;
}

void PassthroughProcessor::process (const float* const* inputs, int numInputs,
                                    float* const* outputs, int numOutputs,
                                    int numSamples) noexcept
{
    numInputs  = juce::jlimit (0, kMaxChannels, inputs  != nullptr ? numInputs  : 0);
    numOutputs = juce::jlimit (0, kMaxChannels, outputs != nullptr ? numOutputs : 0);

    if (numSamples <= 0)
        return;

    const ChannelMap& map = routing.acquire();

    // 1. Input metering (pre-routing, i.e. exactly what the device delivered).
    for (int i = 0; i < numInputs; ++i)
        inputMeters.capture (i, inputs[i], numSamples);

    // 2. If the driver aliased input and output buffers, take a copy of the
    //    inputs first so routes like out1<-in2, out2<-in1 stay correct.
    const float* const* src = inputs;

    if (numInputs > 0 && buffersAlias (inputs, numInputs, outputs, numOutputs))
    {
        if (numSamples > scratchBlockSize)
        {
            for (int o = 0; o < numOutputs; ++o)
                if (outputs[o] != nullptr)
                    juce::FloatVectorOperations::clear (outputs[o], numSamples);

            silencedBlocks.fetch_add (1, std::memory_order_relaxed);
            return;
        }

        for (int i = 0; i < numInputs; ++i)
        {
            auto* dest = const_cast<float*> (scratchPointers[(size_t) i]);
            if (inputs[i] != nullptr)
                juce::FloatVectorOperations::copy (dest, inputs[i], numSamples);
            else
                juce::FloatVectorOperations::clear (dest, numSamples);
        }

        src = scratchPointers.data();
    }

    // 3. Routing + mute. Every output is written.
    const bool isMuted = muted.load (std::memory_order_relaxed);

    for (int o = 0; o < numOutputs; ++o)
    {
        float* out = outputs[o];
        if (out == nullptr)
            continue;

        const int in = map.getSource (o);

        if (! isMuted && in != ChannelMap::kUnmapped && in < numInputs && src[in] != nullptr)
            juce::FloatVectorOperations::copy (out, src[in], numSamples);
        else
            juce::FloatVectorOperations::clear (out, numSamples);

        // 4. Output metering (post-mute: what is actually sent to the device).
        outputMeters.capture (o, out, numSamples);
    }
}

} // namespace liverig
