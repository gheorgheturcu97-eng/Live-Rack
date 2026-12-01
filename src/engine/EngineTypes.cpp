#include "EngineTypes.h"

namespace liverig
{

const char* toString (EngineState state) noexcept
{
    switch (state)
    {
        case EngineState::Stopped:    return "Stopped";
        case EngineState::Running:    return "Running";
        case EngineState::DeviceLost: return "Device lost";
        case EngineState::Error:      return "Error";
    }
    return "Unknown";
}

} // namespace liverig
