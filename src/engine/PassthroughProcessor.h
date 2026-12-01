#pragma once

#include "ChannelMap.h"
#include "MeterBank.h"
#include "RtExchange.h"

#include <atomic>
#include <vector>

namespace liverig
{

/** Phase 1 real-time processing stage: routes device inputs to device outputs
    according to a ChannelMap, with input/output metering and an output mute.

    Real-time contract for process():
      - no locks, no allocation, no system calls, bounded work
      - routing changes arrive as immutable snapshots via RtExchange
      - outputs are always fully written (copied or cleared), never left with
        stale driver data

    Later phases insert per-channel processing (plugin chains) between the
    input and output stages of process(). */
class PassthroughProcessor
{
public:
    PassthroughProcessor();

    //==========================================================================
    // Control thread

    /** Allocates scratch for the given maximum block size. Call while the
        device is stopped. */
    void prepare (int maxBlockSize);

    void setRouting (const ChannelMap& map);
    const ChannelMap& getRouting() const noexcept { return controlCopy; }

    /** Frees routing snapshots the audio thread has retired. Call periodically. */
    void collectGarbage() { routing.collectGarbage(); }

    void setOutputMuted (bool shouldBeMuted) noexcept { muted.store (shouldBeMuted); }
    bool isOutputMuted() const noexcept { return muted.load(); }

    MeterBank& getInputMeters() noexcept  { return inputMeters; }
    MeterBank& getOutputMeters() noexcept { return outputMeters; }

    /** Blocks that could not be processed safely and were output as silence
        (aliased buffers larger than the prepared scratch). Should stay 0. */
    std::uint64_t getSilencedBlockCount() const noexcept { return silencedBlocks.load(); }

    //==========================================================================
    // Audio thread

    void process (const float* const* inputs, int numInputs,
                  float* const* outputs, int numOutputs,
                  int numSamples) noexcept;

private:
    bool buffersAlias (const float* const* inputs, int numInputs,
                       float* const* outputs, int numOutputs) const noexcept;

    RtExchange<ChannelMap> routing;
    ChannelMap controlCopy;

    MeterBank inputMeters, outputMeters;
    std::atomic<bool> muted { true };
    std::atomic<std::uint64_t> silencedBlocks { 0 };

    // Used only when the driver hands us aliased in/out buffers.
    std::vector<float> scratch;
    std::array<const float*, kMaxChannels> scratchPointers {};
    int scratchBlockSize = 0;
};

} // namespace liverig
