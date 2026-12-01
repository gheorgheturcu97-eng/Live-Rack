#pragma once

#include "engine/ChannelChains.h"
#include "engine/PassthroughProcessor.h"

#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

#include <functional>

namespace liverig
{

/** Module B (Plugin Host), control side: the per-input-channel plugin chains.

    Message thread only. Every edit builds a new immutable ChainSnapshot and
    publishes it to the PassthroughProcessor. Plugins are configured (mono, or
    stereo if mono isn't supported) and prepared BEFORE they are published, so
    the audio thread only ever sees ready plugins.

    Plugin instances are created through an injected factory, so the
    application can use AudioPluginFormatManager (AU / VST3) and the tests can
    use in-memory test plugins.

    Not provided (yet): crash isolation. Plugins run in-process; a crashing
    plugin crashes LiveRig. */
class ChannelFxRack
{
public:
    using CreationCallback = std::function<void (std::unique_ptr<juce::AudioPluginInstance>, const juce::String& error)>;
    using Factory = std::function<void (const juce::PluginDescription&, double sampleRate, int blockSize, CreationCallback)>;

    ChannelFxRack (PassthroughProcessor& processor, Factory factory);
    ~ChannelFxRack();

    /** (Re)prepares every plugin. Only call while the audio device is closed
        (AudioEngine::onPrepareProcessing). */
    void setProcessingSpec (double sampleRate, int blockSize);
    double getSampleRate() const noexcept { return sampleRate; }
    int getBlockSize() const noexcept { return blockSize; }

    //==========================================================================
    // Editing

    /** Asynchronously creates the plugin and appends it to the channel. */
    void addPlugin (int channel, const juce::PluginDescription& description,
                    std::function<void (juce::Result)> done = {});

    /** Configures, prepares and inserts an existing instance (index -1 = append). */
    juce::Result insertInstance (int channel, std::unique_ptr<juce::AudioPluginInstance> plugin, int index = -1);

    void removePlugin (int channel, int index);
    void movePlugin (int channel, int fromIndex, int toIndex);
    void clearChannel (int channel);

    void setPluginBypassed (int channel, int index, bool shouldBypass);
    void setChannelBypassed (int channel, bool shouldBypass);
    bool isChannelBypassed (int channel) const;

    /** Channel level in dB (-inf..+12); -100 or below = off. */
    void setChannelGainDb (int channel, float gainDb);
    float getChannelGainDb (int channel) const;

    void setChannelName (int channel, const juce::String& name);
    juce::String getChannelName (int channel) const;

    //==========================================================================
    // Queries
    int getNumPlugins (int channel) const;
    SlotPtr getSlot (int channel, int index) const;
    int getChainLatencySamples (int channel) const;
    int getTotalNumPlugins() const;

    //==========================================================================
    // Persistence: names, bypass, plugin descriptions + state (base64)
    juce::var toVar() const;

    /** Replaces everything with the stored chains. Plugins are recreated one
        after another; done() receives the errors (missing plugins etc.). */
    void restoreFromVar (const juce::var& data, std::function<void (juce::StringArray errors)> done = {});

    /** Message thread notifications. */
    std::function<void()> onChanged;
    /** Called before a slot leaves the rack (e.g. to close its editor window). */
    std::function<void (PluginSlot&)> onSlotRemoved;

private:
    static bool validChannel (int channel) noexcept { return channel >= 0 && channel < kMaxChannels; }
    juce::Result configure (juce::AudioPluginInstance& plugin, int& channelsUsed) const;
    void publish();
    void changed();
    void restoreNext (std::shared_ptr<struct RestoreJob> job);

    PassthroughProcessor& processor;
    Factory factory;
    double sampleRate = 48000.0;
    int blockSize = 64;

    std::array<std::vector<SlotPtr>, kMaxChannels> chains;
    std::array<juce::String, kMaxChannels> names;
    std::array<bool, kMaxChannels> bypassed {};
    std::array<float, kMaxChannels> gainsDb {};

    std::shared_ptr<bool> alive = std::make_shared<bool> (true); // guards async callbacks
};

} // namespace liverig
