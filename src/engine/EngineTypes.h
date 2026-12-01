#pragma once

namespace liverig
{

/** Hard upper bound for channels handled by the engine's preallocated
    structures. The QU-32 USB interface is 32x32; 64 leaves headroom for
    aggregate devices / network audio without reallocating on the audio thread. */
inline constexpr int kMaxChannels = 64;

inline constexpr double kDefaultSampleRate = 48000.0;
inline constexpr int    kDefaultBufferSize = 64;

/** Largest block the processor is prepared for when the device does not
    report one. Blocks larger than the prepared size are still processed
    (no scratch is needed unless inputs and outputs alias). */
inline constexpr int kDefaultMaxBlockSize = 4096;

enum class EngineState
{
    Stopped,     ///< No device open (by user choice).
    Running,     ///< Device open and the authorised callback is streaming.
    DeviceLost,  ///< The chosen device disappeared or stopped. Engine will not switch devices.
    Error        ///< The last open attempt failed.
};

const char* toString (EngineState state) noexcept;

} // namespace liverig
