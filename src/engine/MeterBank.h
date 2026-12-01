#pragma once

#include "EngineTypes.h"

#include <array>
#include <atomic>

namespace liverig
{

/** Per-channel level capture shared between the audio thread (writer) and the
    UI (reader). Lock-free; no allocation.

    The audio thread accumulates the maximum block peak and maximum block mean
    square since the last read. The UI "consumes" them, which resets the
    accumulators, so no transient between two UI frames is ever missed.

    Clip flags are sticky until reset by the user. A sample is counted as a
    clip at or above kClipThreshold (just below 0 dBFS, so full-scale 24-bit
    converter values register) or if it is not finite (NaN/Inf). */
class MeterBank
{
public:
    static constexpr float kClipThreshold = 0.9999f; // ~ -0.0009 dBFS

    struct Reading
    {
        float peak = 0.0f;  ///< linear, max |sample| since last read
        float rms  = 0.0f;  ///< linear, max block RMS since last read
        bool clipped = false;
    };

    MeterBank() noexcept = default;

    //==========================================================================
    // Audio thread
    void capture (int channel, const float* data, int numSamples) noexcept;

    //==========================================================================
    // UI thread
    Reading consume (int channel) noexcept;
    bool isClipped (int channel) const noexcept;
    void resetClip (int channel) noexcept;
    void resetAllClips() noexcept;

private:
    struct alignas (64) Channel
    {
        std::atomic<float> peak { 0.0f };
        std::atomic<float> meanSquare { 0.0f };
        std::atomic<bool> clipped { false };
    };

    std::array<Channel, kMaxChannels> channels;
};

} // namespace liverig
