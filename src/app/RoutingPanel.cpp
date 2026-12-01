#include "RoutingPanel.h"
#include "LiveRigLookAndFeel.h"

namespace liverig
{

static constexpr int kRowHeight = 26;
static constexpr int kSilentId = 1; // combo item id; input i has id i + 2

RoutingPanel::RoutingPanel()
{
    addAndMakeVisible (identityButton);
    addAndMakeVisible (splitButton);
    addAndMakeVisible (clearButton);
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&rowHolder, false);
    viewport.setScrollBarsShown (true, false);

    identityButton.setTooltip ("Route input N to output N. DANGER on a QU-32: if a channel is sourced from USB and its "
                               "USB send comes back to this computer, this creates a digital feedback loop.");

    splitButton.setTooltip ("QU-32 layout: inputs 1-16 (USB sends of local channels) -> outputs 17-32 "
                            "(USB returns to mixer channels 17-32, sourced from USB). Inputs 17-32 unrouted.");
    splitButton.onClick = [this]
    {
        map = ChannelMap::splitInputsToOutputs (0, 16, 16);
        rebuildRows();
        changed();
    };
    identityButton.onClick = [this]
    {
        map = ChannelMap::identity (juce::jmin (numInputs, numOutputs));
        rebuildRows();
        changed();
    };

    clearButton.setTooltip ("Silence every output");
    clearButton.onClick = [this]
    {
        map.clear();
        rebuildRows();
        changed();
    };

    rebuildRows();
}

void RoutingPanel::setChannelCounts (int ins, int outs)
{
    ins = juce::jlimit (0, kMaxChannels, ins);
    outs = juce::jlimit (0, kMaxChannels, outs);
    if (ins == numInputs && outs == numOutputs) return;

    numInputs = ins;
    numOutputs = outs;
    rebuildRows();
}

void RoutingPanel::setMap (const ChannelMap& m)
{
    map = m;
    rebuildRows();
}

void RoutingPanel::setLocked (bool shouldLock)
{
    locked = shouldLock;
    identityButton.setEnabled (! locked);
    splitButton.setEnabled (! locked);
    clearButton.setEnabled (! locked);
    for (auto* r : rows) r->source.setEnabled (! locked);
}

void RoutingPanel::rebuildRows()
{
    rows.clear();

    for (int out = 0; out < numOutputs; ++out)
    {
        auto* row = rows.add (new Row());
        row->label.setText ("Out " + juce::String (out + 1), juce::dontSendNotification);
        row->label.setColour (juce::Label::textColourId, LiveRigLookAndFeel::Palette::creamDim);

        row->source.addItem (juce::String::fromUTF8 ("\xe2\x80\x94 silent"), kSilentId);
        for (int in = 0; in < numInputs; ++in)
            row->source.addItem ("In " + juce::String (in + 1), in + 2);

        const int src = map.getSource (out);
        const int count = map.getNumSources (out);
        const bool valid = count == 1 && src < numInputs;

        if (count > 1)
        {
            juce::StringArray ins;
            for (int in = 0; in < kMaxChannels; ++in)
                if ((map.getSourceMask (out) >> in) & 1u)
                    ins.add (juce::String (in + 1));
            row->source.setTextWhenNothingSelected ("Mix: In " + ins.joinIntoString ("+"));
            row->source.setTooltip ("This output sums several channels. Choosing one input here replaces the mix.");
        }
        else if (src != ChannelMap::kUnmapped && ! valid)
        {
            row->source.setTextWhenNothingSelected ("In " + juce::String (src + 1) + " (not on device)");
        }

        row->source.setSelectedId (valid ? src + 2 : (src == ChannelMap::kUnmapped ? kSilentId : 0),
                                   juce::dontSendNotification);
        row->source.setEnabled (! locked);

        row->source.onChange = [this, out, combo = &row->source]
        {
            const int id = combo->getSelectedId();
            map.setSource (out, id == kSilentId ? ChannelMap::kUnmapped : id - 2);
            changed();
        };

        rowHolder.addAndMakeVisible (row->label);
        rowHolder.addAndMakeVisible (row->source);
    }

    resized();
}

void RoutingPanel::changed()
{
    if (onMapChanged)
        onMapChanged (map);
}

void RoutingPanel::paint (juce::Graphics& g)
{
    LiveRigLookAndFeel::drawGlassPanel (g, getLocalBounds().toFloat().reduced (2.0f), 14.0f);
    LiveRigLookAndFeel::drawEngravedLabel (g, "Routing", { 14, 6, 90, 24 });
}

void RoutingPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto top = area.removeFromTop (30).reduced (2, 3);
    top.removeFromLeft (100); // title
    const int bw = top.getWidth() / 3;
    identityButton.setBounds (top.removeFromLeft (bw - 10).reduced (1, 0));
    splitButton.setBounds (top.removeFromLeft (bw + 20).reduced (1, 0));
    clearButton.setBounds (top.reduced (1, 0));

    viewport.setBounds (area.reduced (2, 4));

    const int width = juce::jmax (100, viewport.getMaximumVisibleWidth());
    rowHolder.setSize (width, numOutputs * kRowHeight);

    for (int i = 0; i < rows.size(); ++i)
    {
        juce::Rectangle<int> r (0, i * kRowHeight, width, kRowHeight);
        rows[i]->label.setBounds (r.removeFromLeft (64));
        rows[i]->source.setBounds (r.reduced (2, 2));
    }
}

} // namespace liverig
