#pragma once

#include "MultitrackRecorder.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <functional>
#include <vector>

namespace liverig
{

/** Fader settings for one recorded track. */
struct TrackMix
{
    float gainDb = 0.0f;   ///< -60 (or lower = off) .. +12
    float pan = 0.0f;      ///< -1 (left) .. +1 (right), constant-power
    bool mute = false;
    bool solo = false;

    static juce::var toVar (const std::vector<TrackMix>& mix);
    static std::vector<TrackMix> fromVar (const juce::var& v, size_t numTracks);
};

/** Live-adjustable mix state shared between the UI and a playback thread. */
struct TrackMixState
{
    std::atomic<float> gain { 1.0f }, panL { 0.70710678f }, panR { 0.70710678f };
    std::atomic<bool> audible { true };

    void set (const TrackMix& m, bool anySolo) noexcept;
};

namespace takemix
{
    /** Linear gain for a fader value (<= -60 dB = 0). */
    float faderGain (float gainDb) noexcept;

    /** Constant-power pan law: centre = -3 dB on each side. */
    void panGains (float pan, float& left, float& right) noexcept;

    /** Whether a track is heard given mute/solo of all tracks. */
    bool audible (const std::vector<TrackMix>& mix, size_t index) noexcept;

    /** Adds one mono track into a stereo mix with the given gains. */
    void addTrack (const float* mono, float* left, float* right, int numSamples, float gainL, float gainR) noexcept;

    /** Offline mixdown of a take to a stereo 24-bit WAV.
        progress(0..1) may return false to cancel. Runs on the calling thread. */
    juce::Result renderToFile (const TakeInfo& take, const std::vector<TrackMix>& mix, const juce::File& output,
                               std::function<bool (double)> progress = {});
}

} // namespace liverig
