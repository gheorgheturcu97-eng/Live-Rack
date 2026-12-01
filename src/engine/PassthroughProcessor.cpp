#include "PassthroughProcessor.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <bit>

namespace liverig
{

PassthroughProcessor::PassthroughProcessor()
    : routing (std::make_unique<ChannelMap>()),
      chainExchange (std::make_unique<ChainSnapshot>())
{
    for (auto& g : channelGain) g.store (1.0f);
    appliedGain.fill (1.0f);
    prepare (kDefaultMaxBlockSize);
}

void PassthroughProcessor::setChannelGain (int channel, float linearGain) noexcept
{
    if (channel >= 0 && channel < kMaxChannels)
        channelGain[(size_t) channel].store (juce::jlimit (0.0f, 8.0f, linearGain));
}

float PassthroughProcessor::getChannelGain (int channel) const noexcept
{
    return (channel >= 0 && channel < kMaxChannels) ? channelGain[(size_t) channel].load() : 0.0f;
}

void PassthroughProcessor::prepare (int maxBlockSize)
{
    maxBlockSize = juce::jmax (1, maxBlockSize);

    if (maxBlockSize == scratchBlockSize)
        return;

    scratchBlockSize = maxBlockSize;
    const auto block = (size_t) maxBlockSize;

    scratch.assign (block * kMaxChannels, 0.0f);
    processed.assign (block * kMaxChannels, 0.0f);
    work.assign (block * 2, 0.0f);

    for (size_t ch = 0; ch < (size_t) kMaxChannels; ++ch)
    {
        scratchPointers[ch] = scratch.data() + ch * block;
        processedPointers[ch] = processed.data() + ch * block;
    }

    workPointers = { work.data(), work.data() + block };
    midi.ensureSize (2048);
}

void PassthroughProcessor::setRouting (const ChannelMap& map)
{
    controlCopy = map;
    routing.publish (std::make_unique<ChannelMap> (map));
}

void PassthroughProcessor::setChains (const ChainSnapshot& chains)
{
    chainExchange.publish (std::make_unique<ChainSnapshot> (chains));
}

void PassthroughProcessor::setChannelBypassed (int channel, bool shouldBypass) noexcept
{
    if (channel >= 0 && channel < kMaxChannels)
        channelBypass[(size_t) channel].store (shouldBypass);
}

bool PassthroughProcessor::isChannelBypassed (int channel) const noexcept
{
    return channel >= 0 && channel < kMaxChannels && channelBypass[(size_t) channel].load();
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

void PassthroughProcessor::runChain (const std::vector<SlotPtr>& chain, const float* input,
                                     float* result, int numSamples) noexcept
{
    if (input != nullptr)
        juce::FloatVectorOperations::copy (result, input, numSamples);
    else
        juce::FloatVectorOperations::clear (result, numSamples);

    for (const auto& slot : chain)
    {
        if (slot == nullptr || slot->plugin == nullptr || slot->bypassed.load (std::memory_order_relaxed))
            continue;

        const int nch = slot->numChannels == 2 ? 2 : 1;

        for (int c = 0; c < nch; ++c)
            juce::FloatVectorOperations::copy (workPointers[(size_t) c], result, numSamples);

        // Non-owning view over preallocated memory (no heap use for <= 32 channels).
        juce::AudioBuffer<float> view (workPointers.data(), nch, numSamples);
        midi.clear();
        slot->plugin->processBlock (view, midi);

        if (nch == 2)
        {
            juce::FloatVectorOperations::add (workPointers[0], workPointers[1], numSamples);
            juce::FloatVectorOperations::multiply (result, workPointers[0], 0.5f, numSamples);
        }
        else
        {
            juce::FloatVectorOperations::copy (result, workPointers[0], numSamples);
        }
    }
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
    const ChainSnapshot& chains = chainExchange.acquire();

    // 1. Input metering (pre-processing: exactly what the device delivered).
    for (int i = 0; i < numInputs; ++i)
        inputMeters.capture (i, inputs[i], numSamples);

    auto* rec = recorder.load (std::memory_order_relaxed);
    if (rec != nullptr)
        rec->capture (MultitrackRecorder::Tap::dry, inputs, numInputs, numSamples);

    // 2. Per-channel sources: dry input, or the result of the channel's chain.
    std::array<const float*, kMaxChannels> src {};
    bool needAliasCopy = numInputs > 0 && buffersAlias (inputs, numInputs, outputs, numOutputs);

    if (needAliasCopy && numSamples > scratchBlockSize)
    {
        for (int o = 0; o < numOutputs; ++o)
            if (outputs[o] != nullptr)
                juce::FloatVectorOperations::clear (outputs[o], numSamples);

        silencedBlocks.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    const bool canRunChains = numSamples <= scratchBlockSize;
    bool skippedChain = false;

    for (int i = 0; i < numInputs; ++i)
    {
        const auto& chain = chains.chains[(size_t) i];
        const bool wantsChain = ! chain.empty() && ! channelBypass[(size_t) i].load (std::memory_order_relaxed);

        if (wantsChain && canRunChains)
        {
            runChain (chain, inputs[i], processedPointers[(size_t) i], numSamples);
            src[(size_t) i] = processedPointers[(size_t) i];
            continue;
        }

        skippedChain |= wantsChain;

        if (needAliasCopy)
        {
            auto* dest = const_cast<float*> (scratchPointers[(size_t) i]);
            if (inputs[i] != nullptr)
                juce::FloatVectorOperations::copy (dest, inputs[i], numSamples);
            else
                juce::FloatVectorOperations::clear (dest, numSamples);
            src[(size_t) i] = dest;
        }
        else
        {
            src[(size_t) i] = inputs[i];
        }
    }

    if (skippedChain)
        chainSkippedBlocks.fetch_add (1, std::memory_order_relaxed);

    if (rec != nullptr)
        rec->capture (MultitrackRecorder::Tap::processed, src.data(), numInputs, numSamples);

    // 3. Channel levels for this block (ramped from the previous value if changed).
    std::array<float, kMaxChannels> gainStart {}, gainEnd {};
    for (int i = 0; i < numInputs; ++i)
    {
        gainStart[(size_t) i] = appliedGain[(size_t) i];
        gainEnd[(size_t) i] = channelGain[(size_t) i].load (std::memory_order_relaxed);
    }

    // 4. Routing / mixing + mute. Each output = sum of its sources. Every output is written.
    const bool isMuted = muted.load (std::memory_order_relaxed);
    const std::uint64_t validInputs = numInputs >= 64 ? ~std::uint64_t (0) : ((std::uint64_t (1) << numInputs) - 1);

    auto* player = playback.load (std::memory_order_relaxed);
    const auto* played = player != nullptr ? player->pull (numSamples) : nullptr;

    for (int o = 0; o < numOutputs; ++o)
    {
        float* out = outputs[o];
        if (out == nullptr)
            continue;

        juce::FloatVectorOperations::clear (out, numSamples);

        if (! isMuted && played != nullptr && (*played)[(size_t) o] != nullptr)
        {
            juce::FloatVectorOperations::copy (out, (*played)[(size_t) o], numSamples); // recorded track replaces live mix
        }
        else if (! isMuted)
        {
            auto mask = map.getSourceMask (o) & validInputs;
            while (mask != 0)
            {
                const int in = std::countr_zero (mask);
                mask &= mask - 1;
                const float* s = src[(size_t) in];
                if (s == nullptr) continue;

                const float g0 = gainStart[(size_t) in], g1 = gainEnd[(size_t) in];
                if (g0 == g1)
                {
                    juce::FloatVectorOperations::addWithMultiply (out, s, g1, numSamples);
                }
                else
                {
                    const float step = (g1 - g0) / (float) numSamples;
                    for (int n = 0; n < numSamples; ++n)
                        out[n] += s[n] * (g0 + step * (float) (n + 1));
                }
            }
        }

        // 5. Output metering (post-mute: what is actually sent to the device).
        outputMeters.capture (o, out, numSamples);
    }

    if (player != nullptr)
        player->endBlock();

    for (int i = 0; i < numInputs; ++i)
        appliedGain[(size_t) i] = gainEnd[(size_t) i];
}

} // namespace liverig
