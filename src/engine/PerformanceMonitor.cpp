#include "PerformanceMonitor.h"

#include <chrono>

namespace liverig
{

void PerformanceMonitor::prepare (double newSampleRate) noexcept
{
    sampleRate.store (newSampleRate > 0.0 ? newSampleRate : 48000.0);
    reset();
}

void PerformanceMonitor::reset() noexcept
{
    callbacks.store (0);
    anomalies.store (0);
    loadLast.store (0.0f);
    loadAverage.store (0.0f);
    lastStartNs.store (0);
    resetPeaks();
}

void PerformanceMonitor::resetPeaks() noexcept
{
    loadPeak.store (0.0f);
    maxIntervalMs.store (0.0);
}

std::int64_t PerformanceMonitor::nowNs() noexcept
{
    using namespace std::chrono;
    return duration_cast<nanoseconds> (steady_clock::now().time_since_epoch()).count();
}

void PerformanceMonitor::recordCallback (std::int64_t startNs, std::int64_t endNs, int numSamples) noexcept
{
    if (numSamples <= 0)
        return;

    const double periodNs = 1.0e9 * (double) numSamples / sampleRate.load (std::memory_order_relaxed);
    const float load = (float) ((double) (endNs - startNs) / periodNs);

    loadLast.store (load, std::memory_order_relaxed);

    const auto n = callbacks.fetch_add (1, std::memory_order_relaxed);
    const float prevAvg = loadAverage.load (std::memory_order_relaxed);
    loadAverage.store (n == 0 ? load : prevAvg + 0.05f * (load - prevAvg), std::memory_order_relaxed);

    if (load > loadPeak.load (std::memory_order_relaxed))
        loadPeak.store (load, std::memory_order_relaxed); // single writer: no CAS needed

    const auto prevStart = lastStartNs.exchange (startNs, std::memory_order_relaxed);
    if (prevStart != 0)
    {
        const double intervalNs = (double) (startNs - prevStart);
        const double intervalMs = intervalNs * 1.0e-6;

        if (intervalMs > maxIntervalMs.load (std::memory_order_relaxed))
            maxIntervalMs.store (intervalMs, std::memory_order_relaxed);

        if (intervalNs > kGapFactor * periodNs)
            anomalies.fetch_add (1, std::memory_order_relaxed);
    }
}

PerformanceMonitor::Snapshot PerformanceMonitor::getSnapshot() const noexcept
{
    Snapshot s;
    s.callbacks = callbacks.load (std::memory_order_relaxed);
    s.timingAnomalies = anomalies.load (std::memory_order_relaxed);
    s.loadLast = loadLast.load (std::memory_order_relaxed);
    s.loadAverage = loadAverage.load (std::memory_order_relaxed);
    s.loadPeak = loadPeak.load (std::memory_order_relaxed);
    s.maxIntervalMs = maxIntervalMs.load (std::memory_order_relaxed);
    return s;
}

} // namespace liverig
