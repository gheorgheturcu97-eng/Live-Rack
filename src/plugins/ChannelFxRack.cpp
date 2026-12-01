#include "ChannelFxRack.h"

namespace liverig
{

struct RestoreJob
{
    struct Item
    {
        int channel = 0;
        juce::PluginDescription description;
        juce::MemoryBlock state;
        bool bypassed = false;
    };

    std::vector<Item> items;
    size_t next = 0;
    juce::StringArray errors;
    std::function<void (juce::StringArray)> done;
};

ChannelFxRack::ChannelFxRack (PassthroughProcessor& p, Factory f)
    : processor (p), factory (std::move (f))
{
}

ChannelFxRack::~ChannelFxRack()
{
    *alive = false;
}

//==============================================================================
void ChannelFxRack::setProcessingSpec (double newSampleRate, int newBlockSize)
{
    JUCE_ASSERT_MESSAGE_THREAD
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    blockSize = juce::jmax (1, newBlockSize);

    for (auto& chain : chains)
        for (auto& slot : chain)
        {
            slot->plugin->releaseResources();
            slot->plugin->prepareToPlay (sampleRate, blockSize);
        }
}

juce::Result ChannelFxRack::configure (juce::AudioPluginInstance& plugin, int& channelsUsed) const
{
    if (plugin.getBusCount (true) == 0 || plugin.getBusCount (false) == 0)
        return juce::Result::fail ("'" + plugin.getName() + "' has no audio input or output (not an effect)");

    auto tryMain = [&plugin] (const juce::AudioChannelSet& set)
    {
        auto layout = plugin.getBusesLayout();

        for (int i = 0; i < layout.inputBuses.size(); ++i)
            layout.inputBuses.getReference (i) = (i == 0 ? set : juce::AudioChannelSet::disabled());
        for (int i = 0; i < layout.outputBuses.size(); ++i)
            layout.outputBuses.getReference (i) = (i == 0 ? set : juce::AudioChannelSet::disabled());

        return plugin.setBusesLayout (layout);
    };

    if (tryMain (juce::AudioChannelSet::mono()))
        channelsUsed = 1;
    else if (tryMain (juce::AudioChannelSet::stereo()))
        channelsUsed = 2;
    else
        return juce::Result::fail ("'" + plugin.getName() + "' supports neither mono nor stereo");

    if (plugin.getTotalNumInputChannels() > 2 || plugin.getTotalNumOutputChannels() > 2)
        return juce::Result::fail ("'" + plugin.getName() + "' needs more than 2 channels");

    return juce::Result::ok();
}

juce::Result ChannelFxRack::insertInstance (int channel, std::unique_ptr<juce::AudioPluginInstance> plugin, int index)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (! validChannel (channel))
        return juce::Result::fail ("Invalid channel");
    if (plugin == nullptr)
        return juce::Result::fail ("No plugin");

    int channelsUsed = 1;
    if (auto r = configure (*plugin, channelsUsed); r.failed())
        return r;

    plugin->prepareToPlay (sampleRate, blockSize); // before the audio thread can see it

    auto slot = std::make_shared<PluginSlot> (std::move (plugin), channelsUsed);
    auto& chain = chains[(size_t) channel];
    const auto pos = (index < 0 || index > (int) chain.size()) ? chain.size() : (size_t) index;
    chain.insert (chain.begin() + (std::ptrdiff_t) pos, std::move (slot));

    publish();
    changed();
    return juce::Result::ok();
}

void ChannelFxRack::addPlugin (int channel, const juce::PluginDescription& description,
                               std::function<void (juce::Result)> done)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (! validChannel (channel) || factory == nullptr)
    {
        if (done) done (juce::Result::fail ("Cannot add plugin"));
        return;
    }

    std::weak_ptr<bool> weakAlive = alive;
    factory (description, sampleRate, blockSize,
             [this, weakAlive, channel, done] (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
             {
                 if (weakAlive.expired())
                     return;

                 auto result = instance != nullptr ? insertInstance (channel, std::move (instance))
                                                   : juce::Result::fail (error.isNotEmpty() ? error : juce::String ("Plugin could not be created"));
                 if (done) done (result);
             });
}

void ChannelFxRack::removePlugin (int channel, int index)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! validChannel (channel)) return;

    auto& chain = chains[(size_t) channel];
    if (index < 0 || index >= (int) chain.size()) return;

    auto slot = chain[(size_t) index];
    if (onSlotRemoved) onSlotRemoved (*slot);

    chain.erase (chain.begin() + index);
    publish(); // the audio thread drops its reference on its next block;
               // the plugin is deleted later in collectGarbage(), on this thread
    changed();
}

void ChannelFxRack::movePlugin (int channel, int fromIndex, int toIndex)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! validChannel (channel)) return;

    auto& chain = chains[(size_t) channel];
    const int n = (int) chain.size();
    if (fromIndex < 0 || fromIndex >= n || toIndex < 0 || toIndex >= n || fromIndex == toIndex) return;

    auto slot = chain[(size_t) fromIndex];
    chain.erase (chain.begin() + fromIndex);
    chain.insert (chain.begin() + toIndex, slot);
    publish();
    changed();
}

void ChannelFxRack::clearChannel (int channel)
{
    if (! validChannel (channel)) return;
    while (! chains[(size_t) channel].empty())
        removePlugin (channel, (int) chains[(size_t) channel].size() - 1);
}

void ChannelFxRack::setPluginBypassed (int channel, int index, bool shouldBypass)
{
    if (auto slot = getSlot (channel, index))
    {
        slot->bypassed.store (shouldBypass);
        changed();
    }
}

void ChannelFxRack::setChannelBypassed (int channel, bool shouldBypass)
{
    if (! validChannel (channel)) return;
    bypassed[(size_t) channel] = shouldBypass;
    processor.setChannelBypassed (channel, shouldBypass);
    changed();
}

bool ChannelFxRack::isChannelBypassed (int channel) const
{
    return validChannel (channel) && bypassed[(size_t) channel];
}

void ChannelFxRack::setChannelGainDb (int channel, float gainDb)
{
    if (! validChannel (channel)) return;
    gainDb = juce::jlimit (-100.0f, 12.0f, gainDb);
    gainsDb[(size_t) channel] = gainDb;
    processor.setChannelGain (channel, gainDb <= -100.0f ? 0.0f : juce::Decibels::decibelsToGain (gainDb));
    changed();
}

float ChannelFxRack::getChannelGainDb (int channel) const
{
    return validChannel (channel) ? gainsDb[(size_t) channel] : 0.0f;
}

void ChannelFxRack::setChannelName (int channel, const juce::String& name)
{
    if (! validChannel (channel)) return;
    names[(size_t) channel] = name.substring (0, 40);
    changed();
}

juce::String ChannelFxRack::getChannelName (int channel) const
{
    return validChannel (channel) ? names[(size_t) channel] : juce::String();
}

//==============================================================================
int ChannelFxRack::getNumPlugins (int channel) const
{
    return validChannel (channel) ? (int) chains[(size_t) channel].size() : 0;
}

SlotPtr ChannelFxRack::getSlot (int channel, int index) const
{
    if (! validChannel (channel)) return nullptr;
    const auto& chain = chains[(size_t) channel];
    return (index >= 0 && index < (int) chain.size()) ? chain[(size_t) index] : nullptr;
}

int ChannelFxRack::getChainLatencySamples (int channel) const
{
    int total = 0;
    if (validChannel (channel))
        for (auto& slot : chains[(size_t) channel])
            if (! slot->bypassed.load())
                total += slot->plugin->getLatencySamples();
    return total;
}

int ChannelFxRack::getTotalNumPlugins() const
{
    int n = 0;
    for (auto& c : chains) n += (int) c.size();
    return n;
}

void ChannelFxRack::publish()
{
    ChainSnapshot snapshot;
    snapshot.chains = chains; // copies shared_ptrs; plugins are shared, not copied
    processor.setChains (snapshot);
}

void ChannelFxRack::changed()
{
    if (onChanged) onChanged();
}

//==============================================================================
juce::var ChannelFxRack::toVar() const
{
    juce::Array<juce::var> channelsArray;

    for (int ch = 0; ch < kMaxChannels; ++ch)
    {
        const auto& chain = chains[(size_t) ch];
        if (chain.empty() && names[(size_t) ch].isEmpty() && ! bypassed[(size_t) ch] && gainsDb[(size_t) ch] == 0.0f)
            continue;

        juce::Array<juce::var> plugins;
        for (auto& slot : chain)
        {
            juce::PluginDescription desc;
            slot->plugin->fillInPluginDescription (desc);

            juce::MemoryBlock state;
            slot->plugin->getStateInformation (state);

            auto* p = new juce::DynamicObject();
            if (auto xml = desc.createXml())
                p->setProperty ("description", xml->toString (juce::XmlElement::TextFormat().singleLine()));
            p->setProperty ("state", state.toBase64Encoding());
            p->setProperty ("bypassed", slot->bypassed.load());
            p->setProperty ("name", slot->plugin->getName());
            plugins.add (juce::var (p));
        }

        auto* c = new juce::DynamicObject();
        c->setProperty ("channel", ch);
        c->setProperty ("name", names[(size_t) ch]);
        c->setProperty ("bypassed", bypassed[(size_t) ch]);
        c->setProperty ("gainDb", gainsDb[(size_t) ch]);
        c->setProperty ("plugins", plugins);
        channelsArray.add (juce::var (c));
    }

    return channelsArray;
}

void ChannelFxRack::restoreFromVar (const juce::var& data, std::function<void (juce::StringArray)> done)
{
    JUCE_ASSERT_MESSAGE_THREAD

    for (int ch = 0; ch < kMaxChannels; ++ch)
    {
        clearChannel (ch);
        names[(size_t) ch].clear();
        bypassed[(size_t) ch] = false;
        processor.setChannelBypassed (ch, false);
        gainsDb[(size_t) ch] = 0.0f;
        processor.setChannelGain (ch, 1.0f);
    }

    auto job = std::make_shared<RestoreJob>();
    job->done = std::move (done);

    if (const auto* arr = data.getArray())
    {
        for (const auto& c : *arr)
        {
            const int ch = (int) c.getProperty ("channel", -1);
            if (! validChannel (ch))
            {
                job->errors.add ("Ignored entry with invalid channel " + juce::String (ch));
                continue;
            }

            names[(size_t) ch] = c.getProperty ("name", "").toString();
            bypassed[(size_t) ch] = (bool) c.getProperty ("bypassed", false);
            processor.setChannelBypassed (ch, bypassed[(size_t) ch]);
            gainsDb[(size_t) ch] = juce::jlimit (-100.0f, 12.0f, (float) c.getProperty ("gainDb", 0.0f));
            processor.setChannelGain (ch, gainsDb[(size_t) ch] <= -100.0f ? 0.0f
                                                                           : juce::Decibels::decibelsToGain (gainsDb[(size_t) ch]));

            if (const auto* plugins = c.getProperty ("plugins", juce::var()).getArray())
            {
                for (const auto& p : *plugins)
                {
                    RestoreJob::Item item;
                    item.channel = ch;
                    item.bypassed = (bool) p.getProperty ("bypassed", false);

                    auto xml = juce::parseXML (p.getProperty ("description", "").toString());
                    if (xml == nullptr || ! item.description.loadFromXml (*xml))
                    {
                        job->errors.add ("Channel " + juce::String (ch + 1) + ": unreadable plugin '"
                                         + p.getProperty ("name", "?").toString() + "'");
                        continue;
                    }

                    item.state.fromBase64Encoding (p.getProperty ("state", "").toString());
                    job->items.push_back (std::move (item));
                }
            }
        }
    }

    changed();
    restoreNext (job);
}

void ChannelFxRack::restoreNext (std::shared_ptr<RestoreJob> job)
{
    if (job->next >= job->items.size() || factory == nullptr)
    {
        if (factory == nullptr && job->next < job->items.size())
            job->errors.add ("No plugin factory available");
        if (job->done) job->done (job->errors);
        return;
    }

    const auto item = job->items[job->next++];
    std::weak_ptr<bool> weakAlive = alive;

    factory (item.description, sampleRate, blockSize,
             [this, weakAlive, job, item] (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
             {
                 if (weakAlive.expired())
                     return;

                 if (instance == nullptr)
                 {
                     job->errors.add ("Channel " + juce::String (item.channel + 1) + ": '" + item.description.name
                                      + "' could not be loaded" + (error.isNotEmpty() ? " (" + error + ")" : juce::String()));
                 }
                 else
                 {
                     if (item.state.getSize() > 0)
                         instance->setStateInformation (item.state.getData(), (int) item.state.getSize());

                     const int index = getNumPlugins (item.channel);
                     if (auto r = insertInstance (item.channel, std::move (instance)); r.failed())
                         job->errors.add ("Channel " + juce::String (item.channel + 1) + ": " + r.getErrorMessage());
                     else
                         setPluginBypassed (item.channel, index, item.bypassed);
                 }

                 restoreNext (job);
             });
}

} // namespace liverig
