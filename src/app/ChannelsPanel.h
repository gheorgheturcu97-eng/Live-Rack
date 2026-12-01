#pragma once

#include "PluginCatalog.h"

#include "engine/AudioEngine.h"
#include "plugins/ChannelFxRack.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <map>

namespace liverig
{

/** Input-centric channel list. For every device input channel:
        number | name | FX (plugin chain) | BYP (processing bypass) | Send to (device output)
    "Send to" edits the same routing table as the Outputs tab. */
class ChannelsPanel final : public juce::Component
{
public:
    ChannelsPanel (AudioEngine& engine, ChannelFxRack& rack, PluginCatalog& catalog);
    ~ChannelsPanel() override;

    void setChannelCounts (int numInputs, int numOutputs);
    void refresh();                       // re-read rack + routing
    void setLocked (bool locked);         // for LIVE MODE later: blocks structural edits

    /** Called after this panel changed routing or the rack (to save settings). */
    std::function<void()> onEdited;

    void openChainEditor (int channel);
    void closeAllWindows();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row;
    class ChainEditor;

    void rebuildRows();
    void edited() { refresh(); if (onEdited) onEdited(); }
    void showPluginWindow (PluginSlot& slot, const juce::String& title);
    void closePluginWindow (PluginSlot& slot);

    AudioEngine& engine;
    ChannelFxRack& rack;
    PluginCatalog& catalog;

    int numInputs = 32, numOutputs = 32;
    bool locked = false;

    juce::Viewport viewport;
    juce::Component rowHolder;
    juce::OwnedArray<Row> rows;

    std::map<int, juce::Component::SafePointer<juce::DocumentWindow>> chainWindows;
    std::map<PluginSlot*, juce::Component::SafePointer<juce::DocumentWindow>> pluginWindows;
};

} // namespace liverig
