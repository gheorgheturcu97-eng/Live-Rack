#include "ChannelsPanel.h"
#include "LiveRigLookAndFeel.h"

namespace liverig
{

using P = LiveRigLookAndFeel::Palette;

static constexpr int kRowHeight = 32;
static constexpr int kNoneId = 1; // "Send to" combo: id = output + 2

//==============================================================================
struct ChannelsPanel::Row
{
    juce::Label number;
    juce::TextEditor name;
    juce::TextButton fx, bypass { "BYP" };
    juce::Slider level { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::ComboBox sendTo;
};

//==============================================================================
/** Window listing one channel's plugin chain. */
class ChannelsPanel::ChainEditor final : public juce::Component
{
public:
    ChainEditor (ChannelsPanel& o, int ch) : owner (o), channel (ch)
    {
        addAndMakeVisible (addButton);
        addAndMakeVisible (managerButton);
        addAndMakeVisible (clearButton);
        addButton.onClick = [this] { showAddMenu(); };
        managerButton.onClick = [this] { owner.catalog.showManagerWindow(); };
        clearButton.onClick = [this]
        {
            owner.rack.clearChannel (channel);
            owner.edited();
        };
        rebuild();
        setSize (560, 360);
    }

    void rebuild()
    {
        items.clear();
        const int n = owner.rack.getNumPlugins (channel);

        for (int i = 0; i < n; ++i)
        {
            auto slot = owner.rack.getSlot (channel, i);
            auto* it = items.add (new Item());
            it->name.setText (juce::String (i + 1) + ".  " + slot->plugin->getName()
                              + (slot->numChannels == 2 ? "  (stereo->mono)" : ""), juce::dontSendNotification);
            it->name.setColour (juce::Label::textColourId, slot->bypassed.load() ? P::creamDim : P::cream);

            it->edit.onClick = [this, i] { if (auto s = owner.rack.getSlot (channel, i)) owner.showPluginWindow (*s, title (*s)); };
            it->bypass.setClickingTogglesState (true);
            it->bypass.setToggleState (slot->bypassed.load(), juce::dontSendNotification);
            it->bypass.setColour (juce::TextButton::buttonOnColourId, P::ledAmber.darker (0.3f));
            it->bypass.setColour (juce::TextButton::buttonColourId, it->bypass.getToggleState() ? P::ledAmber.darker (0.3f)
                                                                                                : findColour (juce::TextButton::buttonColourId));
            it->bypass.onClick = [this, i, b = &it->bypass]
            {
                owner.rack.setPluginBypassed (channel, i, b->getToggleState());
                owner.edited();
            };
            it->up.onClick     = [this, i] { owner.rack.movePlugin (channel, i, i - 1); owner.edited(); };
            it->down.onClick   = [this, i] { owner.rack.movePlugin (channel, i, i + 1); owner.edited(); };
            it->remove.onClick = [this, i] { owner.rack.removePlugin (channel, i); owner.edited(); };
            it->up.setEnabled (i > 0 && ! owner.locked);
            it->down.setEnabled (i < n - 1 && ! owner.locked);
            it->remove.setEnabled (! owner.locked);
            it->remove.setTooltip ("Remove this plugin from the chain");

            for (auto* c : std::initializer_list<juce::Component*> { &it->name, &it->edit, &it->bypass, &it->up, &it->down, &it->remove })
                addAndMakeVisible (c);
        }

        addButton.setEnabled (! owner.locked);
        clearButton.setEnabled (! owner.locked && n > 0);
        resized();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        LiveRigLookAndFeel::drawBackground (g, getLocalBounds());
        LiveRigLookAndFeel::drawGlassPanel (g, getLocalBounds().toFloat().reduced (8.0f), 14.0f);

        const int latency = owner.rack.getChainLatencySamples (channel);
        const double sr = owner.rack.getSampleRate();
        juce::String header = "Channel " + juce::String (channel + 1);
        if (owner.rack.getChannelName (channel).isNotEmpty())
            header << "  -  " << owner.rack.getChannelName (channel);
        LiveRigLookAndFeel::drawEngravedLabel (g, header, { 22, 14, getWidth() - 44, 20 });

        g.setColour (P::creamDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Plugin latency (reported by plugins): " + juce::String (latency) + " samples = "
                        + juce::String (1000.0 * latency / sr, 2) + " ms"
                        + (owner.rack.isChannelBypassed (channel) ? "   |   CHANNEL BYPASSED (dry)" : ""),
                    22, 34, getWidth() - 44, 18, juce::Justification::centredLeft);

        if (items.isEmpty())
        {
            g.setColour (P::creamDim);
            g.drawText ("No plugins on this channel. Press \"+ Add plugin\".", getLocalBounds().withTrimmedTop (60).withTrimmedBottom (50),
                        juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (22, 0).withTrimmedTop (60);
        auto bottom = area.removeFromBottom (54).reduced (0, 10);
        addButton.setBounds (bottom.removeFromLeft (140));
        bottom.removeFromLeft (8);
        managerButton.setBounds (bottom.removeFromLeft (150));
        clearButton.setBounds (bottom.removeFromRight (110));

        for (auto* it : items)
        {
            auto r = area.removeFromTop (34).reduced (0, 3);
            it->remove.setBounds (r.removeFromRight (34));
            it->down.setBounds (r.removeFromRight (34));
            it->up.setBounds (r.removeFromRight (34));
            r.removeFromRight (6);
            it->bypass.setBounds (r.removeFromRight (56));
            it->edit.setBounds (r.removeFromRight (64));
            it->name.setBounds (r);
        }
    }

private:
    struct Item
    {
        juce::Label name;
        juce::TextButton edit { "Edit" }, bypass { "BYP" }, up { juce::String::fromUTF8 ("\xe2\x96\xb2") },
                         down { juce::String::fromUTF8 ("\xe2\x96\xbc") }, remove { juce::String::fromUTF8 ("\xe2\x9c\x95") };
    };

    juce::String title (PluginSlot& s) const
    {
        return "Ch " + juce::String (channel + 1) + " - " + s.plugin->getName();
    }

    void showAddMenu()
    {
        auto effects = owner.catalog.getEffects();
        juce::PopupMenu menu;

        if (effects.isEmpty())
        {
            menu.addItem (1, "No plugins scanned yet - open Plugin manager and press \"Scan\"");
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton),
                                [this] (int r) { if (r == 1) owner.catalog.showManagerWindow(); });
            return;
        }

        std::map<juce::String, juce::PopupMenu> byMaker;
        for (int i = 0; i < effects.size(); ++i)
        {
            const auto& d = effects.getReference (i);
            byMaker[d.manufacturerName.isEmpty() ? "Other" : d.manufacturerName]
                .addItem (i + 1, d.name + "  (" + d.pluginFormatName + ")");
        }
        for (auto& [maker, sub] : byMaker)
            menu.addSubMenu (maker, sub);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton),
            [this, effects] (int r)
            {
                if (r <= 0) return;
                const auto desc = effects[r - 1];
                juce::Component::SafePointer<ChainEditor> safe (this);
                owner.rack.addPlugin (channel, desc, [safe, desc] (juce::Result result)
                {
                    if (safe == nullptr) return;
                    if (result.failed())
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Plugin not added",
                                                                desc.name + ": " + result.getErrorMessage());
                    safe->owner.edited();
                });
            });
    }

    ChannelsPanel& owner;
    int channel;
    juce::OwnedArray<Item> items;
    juce::TextButton addButton { "+ Add plugin" }, managerButton { "Plugin manager" }, clearButton { "Clear chain" };

    friend class ChannelsPanel;
};

//==============================================================================
ChannelsPanel::ChannelsPanel (AudioEngine& e, ChannelFxRack& r, PluginCatalog& c)
    : engine (e), rack (r), catalog (c)
{
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&rowHolder, false);
    viewport.setScrollBarsShown (true, false);

    rack.onSlotRemoved = [this] (PluginSlot& slot) { closePluginWindow (slot); };
    rebuildRows();
}

ChannelsPanel::~ChannelsPanel()
{
    rack.onSlotRemoved = nullptr;
    closeAllWindows();
}

void ChannelsPanel::closeAllWindows()
{
    for (auto& [slot, w] : pluginWindows)
        if (w != nullptr) delete w.getComponent();
    pluginWindows.clear();

    for (auto& [ch, w] : chainWindows)
        if (w != nullptr) delete w.getComponent();
    chainWindows.clear();
}

void ChannelsPanel::setChannelCounts (int ins, int outs)
{
    ins = juce::jlimit (0, kMaxChannels, ins);
    outs = juce::jlimit (0, kMaxChannels, outs);
    if (ins == numInputs && outs == numOutputs) return;
    numInputs = ins;
    numOutputs = outs;
    rebuildRows();
}

void ChannelsPanel::setLocked (bool shouldLock)
{
    locked = shouldLock;
    refresh();
}

void ChannelsPanel::rebuildRows()
{
    rows.clear();

    for (int ch = 0; ch < numInputs; ++ch)
    {
        auto* row = rows.add (new Row());

        row->number.setText (juce::String (ch + 1), juce::dontSendNotification);
        row->number.setJustificationType (juce::Justification::centred);
        row->number.setColour (juce::Label::textColourId, P::brass);
        row->number.setFont (juce::FontOptions (14.0f, juce::Font::bold));

        row->name.setTextToShowWhenEmpty ("Ch " + juce::String (ch + 1), P::creamDim.withAlpha (0.5f));
        row->name.setColour (juce::TextEditor::textColourId, P::cream);
        row->name.setFont (juce::FontOptions (13.0f));
        row->name.setIndents (6, 6);
        row->name.onTextChange = [this, ch, ed = &row->name]
        {
            rack.setChannelName (ch, ed->getText());
            if (onEdited) onEdited();
        };

        row->fx.setTooltip ("Plugin chain for this channel");
        row->fx.onClick = [this, ch] { openChainEditor (ch); };

        row->bypass.setClickingTogglesState (true);
        row->bypass.setTooltip ("Bypass all processing on this channel (dry signal still goes to its output)");
        row->bypass.onClick = [this, ch, b = &row->bypass]
        {
            rack.setChannelBypassed (ch, b->getToggleState());
            refresh();
            if (onEdited) onEdited();
        };

        row->level.setRange (-60.0, 12.0, 0.5);
        row->level.setSkewFactorFromMidPoint (-12.0);
        row->level.setDoubleClickReturnValue (true, 0.0);
        row->level.setTextValueSuffix (" dB");
        row->level.setPopupDisplayEnabled (true, true, this);
        row->level.setColour (juce::Slider::trackColourId, P::brass.withAlpha (0.7f));
        row->level.setColour (juce::Slider::thumbColourId, P::cream);
        row->level.setTooltip ("Channel level into its output / mix (double-click = 0 dB). Far left = off.");
        row->level.onValueChange = [this, ch, sl = &row->level]
        {
            const float db = (float) sl->getValue();
            rack.setChannelGainDb (ch, db <= -60.0f ? -100.0f : db);
        };
        row->level.onDragEnd = [this] { if (onEdited) onEdited(); };

        row->sendTo.setTooltip ("Device output this channel is sent to. Several channels sent to the same "
                                "output are mixed together (e.g. all vocals -> Out 31).");
        row->sendTo.onChange = [this, ch, combo = &row->sendTo]
        {
            const int id = combo->getSelectedId();
            auto map = engine.getRouting();
            map.sendInputTo (ch, id == kNoneId || id == 0 ? ChannelMap::kUnmapped : id - 2);
            engine.setRouting (map);
            refresh();
            if (onEdited) onEdited();
        };

        for (auto* comp : std::initializer_list<juce::Component*> { &row->number, &row->name, &row->level, &row->fx, &row->bypass, &row->sendTo })
            rowHolder.addAndMakeVisible (comp);
    }

    refresh();
    resized();
}

void ChannelsPanel::refresh()
{
    const auto& map = engine.getRouting();

    for (int ch = 0; ch < rows.size(); ++ch)
    {
        auto* row = rows[ch];

        if (! row->name.hasKeyboardFocus (true))
            row->name.setText (rack.getChannelName (ch), juce::dontSendNotification);

        const int n = rack.getNumPlugins (ch);
        row->fx.setButtonText (n == 0 ? "FX" : "FX " + juce::String (n));
        row->fx.setColour (juce::TextButton::buttonColourId,
                           n == 0 ? findColour (juce::TextButton::buttonColourId)
                                  : (rack.isChannelBypassed (ch) ? P::creamDim.darker (0.6f) : P::brass.darker (0.35f)));

        const bool byp = rack.isChannelBypassed (ch);
        row->bypass.setToggleState (byp, juce::dontSendNotification);
        row->bypass.setColour (juce::TextButton::buttonColourId, byp ? P::ledAmber.darker (0.3f)
                                                                     : findColour (juce::TextButton::buttonColourId));

        row->sendTo.clear (juce::dontSendNotification);
        row->sendTo.addItem (juce::String::fromUTF8 ("\xe2\x80\x94 not sent"), kNoneId);
        for (int o = 0; o < numOutputs; ++o)
            row->sendTo.addItem ("Out " + juce::String (o + 1) + (o == ch ? "  (same no. - loop risk on QU-32)" : ""), o + 2);

        if (! row->level.isMouseButtonDown())
        {
            const float db = rack.getChannelGainDb (ch);
            row->level.setValue (db <= -100.0f ? -60.0 : (double) db, juce::dontSendNotification);
        }

        const int dest = map.getFirstOutputFor (ch);
        if (dest != ChannelMap::kUnmapped && map.getNumSources (dest) > 1)
            row->sendTo.setTooltip ("Out " + juce::String (dest + 1) + " is a mix of "
                                    + juce::String (map.getNumSources (dest)) + " channels");
        row->sendTo.setSelectedId (dest == ChannelMap::kUnmapped ? kNoneId : dest + 2, juce::dontSendNotification);
        row->sendTo.setColour (juce::ComboBox::textColourId, dest == ch ? P::ledRed : P::cream);

        row->fx.setEnabled (true);           // opening the chain is always allowed
        row->sendTo.setEnabled (! locked);
        row->level.setEnabled (true); // levels stay adjustable (also in a future LIVE MODE)
        row->name.setReadOnly (locked);
    }

    for (auto& [ch, w] : chainWindows)
        if (w != nullptr)
            if (auto* ed = dynamic_cast<ChainEditor*> (w->getContentComponent()))
                ed->rebuild();
}

void ChannelsPanel::openChainEditor (int channel)
{
    if (auto it = chainWindows.find (channel); it != chainWindows.end() && it->second != nullptr)
    {
        it->second->toFront (true);
        return;
    }

    struct Window final : public juce::DocumentWindow
    {
        Window (const juce::String& t) : DocumentWindow (t, P::bgBottom, closeButton | minimiseButton) {}
        void closeButtonPressed() override { delete this; }
    };

    auto* w = new Window ("Channel " + juce::String (channel + 1) + " - plugin chain");
    w->setUsingNativeTitleBar (true);
    w->setContentOwned (new ChainEditor (*this, channel), true);
    w->setResizable (true, false);
    w->centreWithSize (w->getWidth(), w->getHeight());
    w->setVisible (true);
    chainWindows[channel] = w;
}

void ChannelsPanel::showPluginWindow (PluginSlot& slot, const juce::String& title)
{
    if (auto it = pluginWindows.find (&slot); it != pluginWindows.end() && it->second != nullptr)
    {
        it->second->toFront (true);
        return;
    }

    auto* editor = slot.plugin->hasEditor() ? slot.plugin->createEditorAndMakeActive() : nullptr;
    if (editor == nullptr)
        editor = new juce::GenericAudioProcessorEditor (*slot.plugin);

    struct Window final : public juce::DocumentWindow
    {
        Window (const juce::String& t) : DocumentWindow (t, juce::Colours::black, closeButton | minimiseButton) {}
        void closeButtonPressed() override { delete this; }
    };

    auto* w = new Window (title);
    w->setUsingNativeTitleBar (true);
    w->setContentOwned (editor, true);
    w->setResizable (editor->isResizable(), false);
    w->centreWithSize (w->getWidth(), w->getHeight());
    w->setVisible (true);
    pluginWindows[&slot] = w;
}

void ChannelsPanel::closePluginWindow (PluginSlot& slot)
{
    if (auto it = pluginWindows.find (&slot); it != pluginWindows.end())
    {
        if (it->second != nullptr)
            delete it->second.getComponent(); // editor deleted before the plugin
        pluginWindows.erase (it);
    }
}

//==============================================================================
void ChannelsPanel::paint (juce::Graphics& g)
{
    LiveRigLookAndFeel::drawGlassPanel (g, getLocalBounds().toFloat().reduced (2.0f), 14.0f);

    auto header = getLocalBounds().reduced (12, 0).withTrimmedTop (8).withHeight (18);
    LiveRigLookAndFeel::drawEngravedLabel (g, "Ch", header.removeFromLeft (34), juce::Justification::centred);
    header.removeFromLeft (4);
    LiveRigLookAndFeel::drawEngravedLabel (g, "Name", header.removeFromLeft (header.getWidth() - 96 - 56 - 50 - 150 - 18));
    LiveRigLookAndFeel::drawEngravedLabel (g, "Level", header.removeFromLeft (96), juce::Justification::centred);
    LiveRigLookAndFeel::drawEngravedLabel (g, "Fx", header.removeFromLeft (56), juce::Justification::centred);
    LiveRigLookAndFeel::drawEngravedLabel (g, "Byp", header.removeFromLeft (50), juce::Justification::centred);
    LiveRigLookAndFeel::drawEngravedLabel (g, "Send to", header.withTrimmedLeft (8));
}

void ChannelsPanel::resized()
{
    viewport.setBounds (getLocalBounds().reduced (8, 0).withTrimmedTop (30).withTrimmedBottom (8));

    const int width = juce::jmax (300, viewport.getMaximumVisibleWidth());
    rowHolder.setSize (width, numInputs * kRowHeight);

    for (int i = 0; i < rows.size(); ++i)
    {
        auto r = juce::Rectangle<int> (4, i * kRowHeight, width - 8, kRowHeight).reduced (0, 3);
        auto* row = rows[i];
        row->number.setBounds (r.removeFromLeft (34));
        r.removeFromLeft (4);
        row->sendTo.setBounds (r.removeFromRight (150));
        r.removeFromRight (6);
        row->bypass.setBounds (r.removeFromRight (48).reduced (2, 0));
        row->fx.setBounds (r.removeFromRight (56).reduced (2, 0));
        r.removeFromRight (6);
        row->level.setBounds (r.removeFromRight (96));
        r.removeFromRight (6);
        row->name.setBounds (r);
    }
}

} // namespace liverig
