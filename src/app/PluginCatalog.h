#pragma once

#include "plugins/ChannelFxRack.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace liverig
{

/** The installed-plugin catalogue (AU on macOS, VST3 everywhere), persisted
    in the app data folder, plus the factory the ChannelFxRack uses to
    create instances. Message thread only.

    Scanning uses JUCE's PluginListComponent with a "dead man's pedal" file:
    if a plugin crashes LiveRig during a scan, it is skipped (blacklisted) on
    the next scan instead of crashing again. Scanning is still in-process. */
class PluginCatalog final : private juce::ChangeListener
{
public:
    PluginCatalog();
    ~PluginCatalog() override;

    juce::AudioPluginFormatManager& getFormatManager() noexcept { return formats; }
    juce::KnownPluginList& getKnownPlugins() noexcept { return known; }
    juce::File getDeadMansPedalFile() const;

    /** Only effects (plugins with an audio input), sorted for menus. */
    juce::Array<juce::PluginDescription> getEffects() const;

    ChannelFxRack::Factory makeFactory();

    /** Opens (or brings to front) the plugin manager / scanner window. */
    void showManagerWindow();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { save(); }
    void save();
    static juce::File dataFolder();

    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;
    std::unique_ptr<juce::PropertiesFile> scannerProperties;
    juce::Component::SafePointer<juce::DocumentWindow> managerWindow;
};

} // namespace liverig
