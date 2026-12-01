#include "MeterMath.h"

#include <algorithm>
#include <cmath>

namespace liverig::meter
{

float gainToDb (float gain, float floorDb) noexcept
{
    if (! (gain > 0.0f)) // also catches NaN
        return floorDb;

    return std::max (floorDb, 20.0f * std::log10 (gain));
}

float dbToProportion (float db, float minDb) noexcept
{
    if (db <= minDb)
        return 0.0f;
    if (db >= 0.0f)
        return 1.0f;
    return (db - minDb) / -minDb;
}

void Ballistics::update (float newPeakLinear, float elapsedSeconds) noexcept
{
    elapsedSeconds = std::max (0.0f, elapsedSeconds);
    const float newDb = gainToDb (newPeakLinear);

    // Level: instant attack, constant fall rate.
    const float fallen = std::max (kFloorDb, levelDb - settings.fallDbPerSecond * elapsedSeconds);
    levelDb = std::max (newDb, fallen);

    // Peak hold: hold for peakHoldSeconds, then fall.
    if (newDb >= peakHoldDb)
    {
        peakHoldDb = newDb;
        holdRemaining = settings.peakHoldSeconds;
    }
    else if (holdRemaining > 0.0f)
    {
        const float overrun = elapsedSeconds - holdRemaining;
        holdRemaining = std::max (0.0f, holdRemaining - elapsedSeconds);

        if (overrun > 0.0f)
            peakHoldDb = std::max (levelDb, peakHoldDb - settings.peakFallDbPerSecond * overrun);
    }
    else
    {
        peakHoldDb = std::max (levelDb, peakHoldDb - settings.peakFallDbPerSecond * elapsedSeconds);
    }
}

void Ballistics::reset() noexcept
{
    levelDb = kFloorDb;
    peakHoldDb = kFloorDb;
    holdRemaining = 0.0f;
}

} // namespace liverig::meter
