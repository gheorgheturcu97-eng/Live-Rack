#pragma once

#include "MultitrackRecorder.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <mutex>
#include <thread>

namespace liverig
{

/** Plays a recorded take back to the device outputs, each track on the output
    with the same number as the channel it was recorded from ("virtual
    soundcheck": set those mixer channels to USB and the recording plays
    through the console as if the band were there).

    Real-time design:
      - A background thread reads the WAV files into per-track lock-free FIFOs.
      - The audio thread only pulls from the FIFOs (pull()). If any track lacks
        data for the block, the whole block is silence and counted as an
        underrun, so tracks never drift apart. No allocation, locks or file I/O
        on the audio thread.
      - load/start/stop/seek run on the message thread; stop waits until the
        audio thread has left pull() before touching the buffers. */
class TakeStreamer
{
public:
    TakeStreamer();
    ~TakeStreamer();

    //==========================================================================
    // Message thread
    juce::Result load (const TakeInfo& take, int maxBlockSize = 4096, double bufferSeconds = 2.0);
    void unload();
    void start();
    void stop();
    void seekSeconds (double seconds); ///< stops if playing; call start() again

    bool isLoaded() const noexcept { return loaded; }
    bool isPlaying() const noexcept { return playing.load(); }
    double getPositionSeconds() const noexcept;
    double getLengthSeconds() const noexcept;
    double getSampleRate() const noexcept { return sampleRate; }
    std::uint64_t getUnderruns() const noexcept { return underruns.load(); }
    juce::String getTitle() const { return title; }

    //==========================================================================
    // Audio thread
    /** Pulls numSamples for every track. Returns per-output pointers (nullptr =
        no track on that output) or nullptr when not playing / underrun. The
        pointers stay valid until the next pull(). */
    const std::array<const float*, kMaxChannels>* pull (int numSamples) noexcept;

    /** Must be called after the block's outputs were written (balances pull()). */
    void endBlock() noexcept { audioInside.fetch_sub (1, std::memory_order_acq_rel); }

private:
    struct Track
    {
        int output = 0;
        std::unique_ptr<juce::AudioFormatReader> reader;
        std::vector<float> ring;
        std::unique_ptr<juce::AbstractFifo> fifo;
        std::vector<float> block;  // audio-thread pull buffer
    };

    void fillLoop();
    bool fillOnce();               // background thread, under fillLock
    void resetBuffers (juce::int64 position);

    std::vector<Track> tracks;
    std::array<const float*, kMaxChannels> outputPointers {};
    std::vector<float> readScratch;

    std::atomic<bool> playing { false }, quit { false };
    std::atomic<int> audioInside { 0 };
    std::atomic<std::uint64_t> underruns { 0 };
    std::atomic<juce::int64> playedSamples { 0 };
    juce::int64 readPosition = 0, lengthSamples = 0; // guarded by fillLock
    std::mutex fillLock;                             // background + message thread only
    double sampleRate = 48000.0;
    int maxBlock = 0;
    bool loaded = false;
    juce::String title;
    std::thread filler;
};

} // namespace liverig
