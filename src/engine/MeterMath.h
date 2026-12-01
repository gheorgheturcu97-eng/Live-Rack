#pragma once

namespace liverig::meter
{

inline constexpr float kFloorDb = -100.0f;

/** Linear gain -> dBFS, clamped to floorDb for silence. */
float gainToDb (float gain, float floorDb = kFloorDb) noexcept;

/** Maps a dB value onto [0, 1] for drawing between minDb and 0 dBFS. */
float dbToProportion (float db, float minDb = -60.0f) noexcept;

/** UI-side meter ballistics: instant attack, linear-in-dB fall, peak hold.
    Pure and deterministic so it can be unit tested. */
class Ballistics
{
public:
    struct Settings
    {
        float fallDbPerSecond = 24.0f;
        float peakHoldSeconds = 1.5f;
        float peakFallDbPerSecond = 12.0f;
    };

    Ballistics() noexcept = default;
    explicit Ballistics (Settings s) noexcept : settings (s) {}

    /** Feed the latest captured peak (linear) and elapsed time since the
        previous update. */
    void update (float newPeakLinear, float elapsedSeconds) noexcept;

    float getLevelDb() const noexcept { return levelDb; }
    float getPeakHoldDb() const noexcept { return peakHoldDb; }
    void reset() noexcept;

private:
    Settings settings;
    float levelDb = kFloorDb;
    float peakHoldDb = kFloorDb;
    float holdRemaining = 0.0f;
};

} // namespace liverig::meter
