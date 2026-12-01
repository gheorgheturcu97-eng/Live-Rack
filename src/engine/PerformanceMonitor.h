#pragma once

#include <atomic>
#include <cstdint>

namespace liverig
{

/** Measures the engine's own audio callback.

    What is measured (on the audio thread, using a monotonic clock):
      - callback count
      - callback processing time as a fraction of the buffer period ("DSP load")
      - interval between successive callback starts

    "Timing anomalies" counts callbacks that started more than kGapFactor
    buffer periods after the previous one. This is a heuristic indicator, NOT a
    confirmed dropout: Core Audio may legitimately deliver irregular callback
    timing. Confirmed device overloads come from the device's own xrun count
    (AudioIODevice::getXRunCount), reported separately by AudioEngine. */
class PerformanceMonitor
{
public:
    static constexpr double kGapFactor = 1.5;

    struct Snapshot
    {
        std::uint64_t callbacks = 0;
        std::uint64_t timingAnomalies = 0;
        float loadLast = 0.0f;     ///< processing time / buffer period, last callback
        float loadAverage = 0.0f;  ///< exponential moving average
        float loadPeak = 0.0f;     ///< max since last resetPeaks()
        double maxIntervalMs = 0.0;///< max callback interval since last resetPeaks()
    };

    /** Call from the control thread while the device is stopped. */
    void prepare (double sampleRate) noexcept;
    void reset() noexcept;
    void resetPeaks() noexcept;

    /** Audio thread: timestamps in nanoseconds from a monotonic clock. Public so
        tests can inject deterministic times. */
    void recordCallback (std::int64_t startNs, std::int64_t endNs, int numSamples) noexcept;

    /** Audio thread: monotonic now in ns. */
    static std::int64_t nowNs() noexcept;

    Snapshot getSnapshot() const noexcept;

private:
    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<std::uint64_t> callbacks { 0 };
    std::atomic<std::uint64_t> anomalies { 0 };
    std::atomic<float> loadLast { 0.0f };
    std::atomic<float> loadAverage { 0.0f };
    std::atomic<float> loadPeak { 0.0f };
    std::atomic<double> maxIntervalMs { 0.0 };
    std::atomic<std::int64_t> lastStartNs { 0 };
};

} // namespace liverig
