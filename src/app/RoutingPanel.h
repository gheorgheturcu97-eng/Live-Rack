#pragma once

#include "engine/ChannelMap.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace liverig
{

/** One row per device output: choose which input feeds it (or silence).
    Every change is a deliberate user action and is applied immediately. */
class RoutingPanel final : public juce::Component
{
public:
    RoutingPanel();

    void setChannelCounts (int numInputs, int numOutputs);
    void setMap (const ChannelMap& map);
    void setLocked (bool locked);

    std::function<void (const ChannelMap&)> onMapChanged;

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void rebuildRows();
    void changed();

    struct Row
    {
        juce::Label label;
        juce::ComboBox source;
    };

    ChannelMap map;
    int numInputs = 32, numOutputs = 32;
    bool locked = false;

    juce::TextButton identityButton { "1:1" }, splitButton { "1-16>17-32" }, clearButton { "Clear" };
    juce::Viewport viewport;
    juce::Component rowHolder;
    juce::OwnedArray<Row> rows;
};

} // namespace liverig
