#include "MeterBank.h"

#include <cmath>
#include <limits>

namespace liverig
{

namespace
{
    void storeMax (std::atomic<float>& target, float value) noexcept
    {
        auto prev = target.load (std::memory_order_relaxed);
        while (value > prev && ! target.compare_exchange_weak (prev, value, std::memory_order_relaxed))
        {
        }
    }
}

void MeterBank::capture (int channel, const float* data, int numSamples) noexcept
{
    if (channel < 0 || channel >= kMaxChannels || data == nullptr || numSamples <= 0)
        return;

    float peak = 0.0f;
    float sumSquares = 0.0f;
    bool nonFinite = false;

    for (int i = 0; i < numSamples; ++i)
    {
        const float s = data[i];
        const float a = std::fabs (s);
        // Not-finite check that survives fast-math flags: NaN/Inf fail the range test.
        nonFinite |= ! (a <= std::numeric_limits<float>::max());
        peak = a > peak ? a : peak;
        sumSquares += s * s;
    }

    auto& ch = channels[(size_t) channel];

    if (nonFinite)
    {
        ch.clipped.store (true, std::memory_order_relaxed);
        storeMax (ch.peak, 1.0f);
        return;
    }

    storeMax (ch.peak, peak);
    storeMax (ch.meanSquare, sumSquares / (float) numSamples);

    if (peak >= kClipThreshold)
        ch.clipped.store (true, std::memory_order_relaxed);
}

MeterBank::Reading MeterBank::consume (int channel) noexcept
{
    if (channel < 0 || channel >= kMaxChannels)
        return {};

    auto& ch = channels[(size_t) channel];
    Reading r;
    r.peak = ch.peak.exchange (0.0f, std::memory_order_relaxed);
    r.rms = std::sqrt (ch.meanSquare.exchange (0.0f, std::memory_order_relaxed));
    r.clipped = ch.clipped.load (std::memory_order_relaxed);
    return r;
}

bool MeterBank::isClipped (int channel) const noexcept
{
    return channel >= 0 && channel < kMaxChannels
        && channels[(size_t) channel].clipped.load (std::memory_order_relaxed);
}

void MeterBank::resetClip (int channel) noexcept
{
    if (channel >= 0 && channel < kMaxChannels)
        channels[(size_t) channel].clipped.store (false, std::memory_order_relaxed);
}

void MeterBank::resetAllClips() noexcept
{
    for (auto& ch : channels)
        ch.clipped.store (false, std::memory_order_relaxed);
}

} // namespace liverig
