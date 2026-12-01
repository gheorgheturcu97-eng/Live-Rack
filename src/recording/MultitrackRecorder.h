#pragma once

#include "engine/EngineTypes.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <memory>
#include <vector>

namespace liverig
{

/** Multitrack recorder: one mono 24-bit WAV per armed input channel.

    Real-time design:
      - capture() is called from the audio thread. It only copies samples into
        each track's pre-allocated FIFO (juce::AudioFormatWriter::ThreadedWriter,
        lock-free AbstractFifo) — no allocation, no locks, no file access.
      - A background TimeSliceThread writes the FIFOs to disk.
      - If the disk can't keep up and a FIFO is full, that block is DROPPED and
        counted (getDroppedBlocks()); the audio thread never waits.
      - start()/stop() run on the message thread. stop() unpublishes the session
        and waits (on the message thread) until the audio thread has left it
        before closing the files.

    A take is a folder: "<root>/<yyyy-mm-dd hh-mm-ss>/NN Name.wav" plus
    take.json (sample rate, tracks, start time, duration, dropped blocks). */
class MultitrackRecorder
{
public:
    enum class Tap
    {
        dry,       ///< exactly what the device delivered (best for mixing later)
        processed  ///< after the channel's plugin chain, before its level
    };

    struct Track
    {
        int channel = 0;        ///< 0-based input channel
        juce::String name;      ///< used in the file name
    };

    struct Setup
    {
        juce::File rootFolder;  ///< takes are created inside it
        double sampleRate = 48000.0;
        Tap tap = Tap::dry;
        std::vector<Track> tracks;
        int bitDepth = 24;
        double fifoSeconds = 4.0; ///< per-track buffer between audio thread and disk
    };

    MultitrackRecorder();
    ~MultitrackRecorder();

    /** ~/Music/LiveRig Recordings */
    static juce::File defaultRootFolder();

    //==========================================================================
    // Message thread
    juce::Result start (const Setup& setup);
    void stop();

    bool isRecording() const noexcept { return active.load() != nullptr; }
    juce::File getCurrentTakeFolder() const { return currentFolder; }
    double getRecordedSeconds() const noexcept;
    std::uint64_t getDroppedBlocks() const noexcept { return dropped.load(); }
    Tap getTap() const noexcept;
    int getNumTracks() const noexcept;

    //==========================================================================
    // Audio thread
    /** channelData[i] is input channel i (may be nullptr). */
    void capture (Tap tap, const float* const* channelData, int numChannels, int numSamples) noexcept;

private:
    struct Session;

    std::atomic<Session*> active { nullptr };
    std::atomic<int> audioInside { 0 };
    std::atomic<std::uint64_t> samplesRecorded { 0 }, dropped { 0 };
    std::unique_ptr<Session> owned;  // message thread
    juce::File currentFolder;
    juce::TimeSliceThread writerThread { "LiveRig recorder" };
};

/** A recorded take on disk (read side, message thread). */
struct TakeInfo
{
    juce::File folder;
    juce::String title;             ///< folder name
    double sampleRate = 0.0;
    double durationSeconds = 0.0;
    std::uint64_t droppedBlocks = 0;
    juce::StringArray trackNames;
    juce::Array<juce::File> trackFiles;
    juce::var mix;                  ///< saved fader settings (may be void)

    static std::optional<TakeInfo> load (const juce::File& folder);
    static juce::Array<TakeInfo> scan (const juce::File& rootFolder); ///< newest first
    juce::Result saveMix (const juce::var& mixSettings) const;
};

} // namespace liverig
