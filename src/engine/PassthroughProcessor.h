#pragma once

#include "ChannelChains.h"
#include "ChannelMap.h"
#include "MeterBank.h"
#include "RtExchange.h"
#include "recording/MultitrackRecorder.h"
#include "recording/TakeStreamer.h"

#include <atomic>
#include <vector>

namespace liverig
{

/** The real-time processing stage:

        device inputs -> input meters -> per-channel plugin chain -> routing -> mute -> output meters -> device outputs

    Real-time contract for process():
      - no locks, no allocation, no system calls in LiveRig's own code
        (hosted plugins run their own code; their real-time behaviour is up
        to the plugin)
      - routing and plugin chains arrive as immutable snapshots via RtExchange
      - outputs are always fully written (copied or cleared) */
class PassthroughProcessor
{
public:
    PassthroughProcessor();

    //==========================================================================
    // Control thread

    /** Allocates scratch for the given maximum block size. Call while the
        device is stopped. */
    void prepare (int maxBlockSize);
    int getPreparedBlockSize() const noexcept { return scratchBlockSize; }

    void setRouting (const ChannelMap& map);
    const ChannelMap& getRouting() const noexcept { return controlCopy; }

    /** Publishes new chains. Every plugin in them must already be prepared. */
    void setChains (const ChainSnapshot& chains);

    /** Recorder fed from the audio thread (dry tap after input metering,
        processed tap after the plugin chains). Set once, before audio runs. */
    void setRecorder (MultitrackRecorder* r) noexcept { recorder.store (r); }

    /** Virtual-soundcheck playback: while it plays, every output that has a
        recorded track carries that track instead of its live mix (the mute
        still silences everything). Set once, before audio runs. */
    void setPlayback (TakeStreamer* p) noexcept { playback.store (p); }

    /** Per-input-channel level applied after its plugin chain, before routing
        (i.e. its fader into every output / mix it feeds). Smoothed over one
        block on change, so moving it doesn't click. 1.0 = unity. */
    void setChannelGain (int channel, float linearGain) noexcept;
    float getChannelGain (int channel) const noexcept;

    /** Live per-channel processing bypass (dry signal passes). */
    void setChannelBypassed (int channel, bool shouldBypass) noexcept;
    bool isChannelBypassed (int channel) const noexcept;

    /** Frees snapshots (and plugins no longer referenced) the audio thread
        has retired. Call periodically on the message thread. */
    void collectGarbage()
    {
        routing.collectGarbage();
        chainExchange.collectGarbage();
    }

    /** ONLY while no device is running (e.g. at shutdown): adopts the latest
        snapshots on this thread and frees everything retired, so plugins can
        be released before the plugin formats are torn down. */
    void flushWhileStopped()
    {
        routing.acquire();
        chainExchange.acquire();
        collectGarbage();
    }

    void setOutputMuted (bool shouldBeMuted) noexcept { muted.store (shouldBeMuted); }
    bool isOutputMuted() const noexcept { return muted.load(); }

    MeterBank& getInputMeters() noexcept  { return inputMeters; }
    MeterBank& getOutputMeters() noexcept { return outputMeters; }

    /** Blocks that could not be processed safely and were output as silence
        (aliased buffers larger than the prepared scratch). Should stay 0. */
    std::uint64_t getSilencedBlockCount() const noexcept { return silencedBlocks.load(); }

    /** Blocks where plugin chains were skipped (dry signal passed) because
        the block was larger than prepared. Should stay 0. */
    std::uint64_t getChainSkippedBlockCount() const noexcept { return chainSkippedBlocks.load(); }

    //==========================================================================
    // Audio thread

    void process (const float* const* inputs, int numInputs,
                  float* const* outputs, int numOutputs,
                  int numSamples) noexcept;

private:
    bool buffersAlias (const float* const* inputs, int numInputs,
                       float* const* outputs, int numOutputs) const noexcept;

    void runChain (const std::vector<SlotPtr>& chain, const float* input, float* result, int numSamples) noexcept;

    RtExchange<ChannelMap> routing;
    RtExchange<ChainSnapshot> chainExchange;
    ChannelMap controlCopy;

    std::atomic<MultitrackRecorder*> recorder { nullptr };
    std::atomic<TakeStreamer*> playback { nullptr };
    std::array<std::atomic<bool>, kMaxChannels> channelBypass {};
    std::array<std::atomic<float>, kMaxChannels> channelGain;  // target, set by the control thread
    std::array<float, kMaxChannels> appliedGain;               // audio thread only

    MeterBank inputMeters, outputMeters;
    std::atomic<bool> muted { true };
    std::atomic<std::uint64_t> silencedBlocks { 0 }, chainSkippedBlocks { 0 };

    // All allocated in prepare(), on the control thread.
    int scratchBlockSize = 0;
    std::vector<float> scratch;     // copies of inputs when the driver aliases buffers
    std::array<const float*, kMaxChannels> scratchPointers {};
    std::vector<float> processed;   // per-channel chain results
    std::array<float*, kMaxChannels> processedPointers {};
    std::vector<float> work;        // 2 x block: plugin I/O buffer
    std::array<float*, 2> workPointers {};
    juce::MidiBuffer midi;          // always empty; plugins may write to it
};

} // namespace liverig
