#include "PluginCatalog.h"
#include "LiveRigLookAndFeel.h"

#include "plugins/BuiltinPlugins.h"

namespace liverig
{

juce::File PluginCatalog::dataFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("LiveRig");
}

PluginCatalog::PluginCatalog()
{
    juce::addDefaultFormatsToManager (formats); // AU (macOS) + VST3 as enabled at build time

    dataFolder().createDirectory();

    if (auto xml = juce::parseXML (dataFolder().getChildFile ("plugins.xml")))
        known.recreateFromXml (*xml);

    juce::PropertiesFile::Options opts;
    opts.applicationName = "LiveRigScanner";
    opts.filenameSuffix = ".settings";
    opts.folderName = "LiveRig";
    opts.osxLibrarySubFolder = "Application Support";
    scannerProperties = std::make_unique<juce::PropertiesFile> (opts);

    known.addChangeListener (this);
}

PluginCatalog::~PluginCatalog()
{
    known.removeChangeListener (this);
    if (managerWindow != nullptr)
        delete managerWindow.getComponent();
}

juce::File PluginCatalog::getDeadMansPedalFile() const
{
    return dataFolder().getChildFile ("scan-in-progress.txt");
}

void PluginCatalog::save()
{
    if (auto xml = known.createXml())
        xml->writeTo (dataFolder().getChildFile ("plugins.xml"));
}

juce::Array<juce::PluginDescription> PluginCatalog::getEffects() const
{
    juce::Array<juce::PluginDescription> effects = builtin::descriptions(); // LiveRig's own, always available
    for (const auto& d : known.getTypes())
        if (! d.isInstrument && d.numInputChannels > 0)
            effects.add (d);

    std::stable_sort (effects.begin(), effects.end(), [] (const auto& a, const auto& b)
    {
        // LiveRig's own effects first, in vocal-chain order (as listed by builtin::descriptions)
        const bool aOwn = a.pluginFormatName == builtin::kFormatName, bOwn = b.pluginFormatName == builtin::kFormatName;
        if (aOwn || bOwn) return aOwn && ! bOwn;
        return a.manufacturerName.compareIgnoreCase (b.manufacturerName) < 0
            || (a.manufacturerName.equalsIgnoreCase (b.manufacturerName) && a.name.compareIgnoreCase (b.name) < 0);
    });
    return effects;
}

ChannelFxRack::Factory PluginCatalog::makeFactory()
{
    return [this] (const juce::PluginDescription& d, double sr, int block, ChannelFxRack::CreationCallback cb)
    {
        if (d.pluginFormatName == builtin::kFormatName)
        {
            auto p = builtin::create (d.name);
            const auto error = p == nullptr ? "Unknown LiveRig effect '" + d.name + "'" : juce::String();
            cb (std::move (p), error);
            return;
        }

        formats.createPluginInstanceAsync (d, sr, block,
            [cb] (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
            {
                cb (std::move (instance), error);
            });
    };
}

void PluginCatalog::showManagerWindow()
{
    if (managerWindow != nullptr)
    {
        managerWindow->toFront (true);
        return;
    }

    /** Explicit "Scan <format>" buttons above JUCE's plugin list. */
    struct Content final : public juce::Component
    {
        explicit Content (PluginCatalog& c)
            : list (c.formats, c.known, c.getDeadMansPedalFile(), c.scannerProperties.get(), true)
        {
            for (auto* format : c.formats.getFormats())
            {
                auto* b = scanButtons.add (new juce::TextButton ("Scan " + format->getName()));
                b->setTooltip ("Search this computer for " + format->getName() + " plugins");
                b->onClick = [this, format] { list.scanFor (*format); };
                addAndMakeVisible (b);
            }
            addAndMakeVisible (list);
            setSize (760, 560);
        }

        void paint (juce::Graphics& g) override
        {
            LiveRigLookAndFeel::drawBackground (g, getLocalBounds());
            g.setColour (LiveRigLookAndFeel::Palette::creamDim);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("Scanning loads each plugin once. If one crashes LiveRig, it is skipped on the next scan.",
                        getLocalBounds().removeFromTop (70).removeFromBottom (24).reduced (12, 0),
                        juce::Justification::centredLeft);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            auto top = r.removeFromTop (70).reduced (10, 0).removeFromTop (46).reduced (0, 8);
            for (auto* b : scanButtons)
            {
                b->setBounds (top.removeFromLeft (170));
                top.removeFromLeft (8);
            }
            list.setBounds (r);
        }

        juce::PluginListComponent list;
        juce::OwnedArray<juce::TextButton> scanButtons;
    };

    struct Window final : public juce::DocumentWindow
    {
        Window (PluginCatalog& c)
            : DocumentWindow ("Plugins - scan and manage", LiveRigLookAndFeel::Palette::bgBottom, allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new Content (c), false);
            setResizable (true, false);
            centreWithSize (760, 560);
            setVisible (true);
        }

        void closeButtonPressed() override { delete this; }
    };

    managerWindow = new Window (*this);
}

} // namespace liverig
