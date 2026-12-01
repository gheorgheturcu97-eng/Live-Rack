#pragma once

#include "engine/ChannelMap.h"
#include "engine/EngineConfig.h"

#include <juce_core/juce_core.h>

#include <optional>

namespace liverig
{

/** Phase 1 persistence: the last used engine configuration and routing.
    Precursor to the Phase 6 Session Manager (Module H).

    Runs on the message thread only, never on the audio thread. Writes go to a
    temporary file which then replaces the target, so a crash mid-write
    can't leave a half-written settings file. */
struct AppSettings
{
    static constexpr int kSchemaVersion = 1;

    EngineConfig engine;
    ChannelMap routing; // default: every output silent until the operator routes it
    juce::var channels;  // ChannelFxRack::toVar(): names, bypass, plugin chains + state (may be void)
    juce::var recording; // armed channels + tap (may be void)

    juce::String toJson() const;
    static std::optional<AppSettings> fromJson (const juce::String& json, juce::String& error);
};

class SettingsStore
{
public:
    explicit SettingsStore (juce::File file);

    /** ~/Library/Application Support/LiveRig/settings.json on macOS. */
    static juce::File defaultLocation();

    juce::Result save (const AppSettings& settings) const;
    std::optional<AppSettings> load (juce::String& error) const;

    const juce::File& getFile() const noexcept { return file; }

private:
    juce::File file;
};

} // namespace liverig
