// Plugin-chain tests (Module B). Uses small in-memory TEST plugins so the
// chain logic can be verified without third-party plugins. Compatibility
// with real AU / VST3 plugins is NOT covered here and must be tested on the
// target machine with the plugins actually used.

#include "AllocationTracker.h"
#include "VirtualAudioDevice.h"

#include "engine/AudioEngine.h"
#include "engine/PassthroughProcessor.h"
#include "plugins/ChannelFxRack.h"

#include <thread>

using namespace liverig;

namespace
{

/** y = x * gain + offset. Optional stereo-only / instrument / latency variants. */
class TestPlugin final : public juce::AudioPluginInstance
{
public:
    enum class Kind { monoOrStereo, stereoOnly, instrument };

    static inline std::atomic<int> live { 0 };
    static inline std::atomic<bool> destroyedOffMessageThread { false };
    static inline std::atomic<int> prepareCalls { 0 };
    static inline std::atomic<double> lastPreparedRate { 0.0 };
    static inline std::atomic<int> lastPreparedBlock { 0 };

    TestPlugin (juce::String nameToUse, float g, float o = 0.0f, Kind k = Kind::monoOrStereo, int latency = 0)
        : juce::AudioPluginInstance (makeBuses (k)), name (std::move (nameToUse)), gain (g), offset (o), kind (k)
    {
        setLatencySamples (latency);
        ++live;
    }

    ~TestPlugin() override
    {
        if (! juce::MessageManager::getInstance()->isThisTheMessageThread())
            destroyedOffMessageThread = true;
        --live;
    }

    static BusesProperties makeBuses (Kind k)
    {
        if (k == Kind::instrument)
            return BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true);
        return BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Out", juce::AudioChannelSet::stereo(), true);
    }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto out = l.getMainOutputChannelSet();
        if (kind == Kind::instrument)
            return out == juce::AudioChannelSet::stereo();
        const auto in = l.getMainInputChannelSet();
        if (kind == Kind::stereoOnly)
            return in == juce::AudioChannelSet::stereo() && out == juce::AudioChannelSet::stereo();
        return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        for (int c = 0; c < buffer.getNumChannels(); ++c)
        {
            auto* d = buffer.getWritePointer (c);
            // stereo-only variant: right channel silenced so the mono fold-down is observable
            const float g = (kind == Kind::stereoOnly && c == 1) ? 0.0f : gain.load();
            for (int n = 0; n < buffer.getNumSamples(); ++n)
                d[n] = d[n] * g + offset;
        }
    }

    void prepareToPlay (double sr, int block) override { ++prepareCalls; lastPreparedRate = sr; lastPreparedBlock = block; }
    void releaseResources() override {}
    const juce::String getName() const override { return name; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        const float g = gain.load();
        dest.append (&g, sizeof (g));
    }

    void setStateInformation (const void* data, int size) override
    {
        if (size == (int) sizeof (float))
        {
            float g;
            std::memcpy (&g, data, sizeof (g));
            gain = g;
        }
    }

    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = name;
        d.descriptiveName = name;
        d.pluginFormatName = "Test";
        d.manufacturerName = "LiveRig tests";
        d.fileOrIdentifier = name;
        d.uniqueId = d.deprecatedUid = name.hashCode();
        d.numInputChannels = getTotalNumInputChannels();
        d.numOutputChannels = getTotalNumOutputChannels();
    }

    juce::String name;
    std::atomic<float> gain;
    float offset;
    Kind kind;
};

/** Factory used by the rack in tests: creates TestPlugins by name. */
ChannelFxRack::Factory testFactory()
{
    return [] (const juce::PluginDescription& d, double, int, ChannelFxRack::CreationCallback cb)
    {
        if (d.name.startsWith ("missing"))
            cb (nullptr, "not installed");
        else
            cb (std::make_unique<TestPlugin> (d.name, 1.0f), {});
    };
}

std::unique_ptr<TestPlugin> gainPlugin (float g, float offset = 0.0f)
{
    return std::make_unique<TestPlugin> ("gain", g, offset);
}

/** Runs one block through the processor: inputs are DC (ch + 1) / 128. */
struct Block
{
    explicit Block (int channels = 8, int samples = 64) : in (channels, samples), out (channels, samples)
    {
        for (int c = 0; c < channels; ++c)
            juce::FloatVectorOperations::fill (in.getWritePointer (c), test::inputDcValue (c), samples);
    }

    void run (PassthroughProcessor& p)
    {
        p.process (in.getArrayOfReadPointers(), in.getNumChannels(), out.getArrayOfWritePointers(),
                   out.getNumChannels(), out.getNumSamples());
    }

    float outValue (int ch) const { return out.getSample (ch, out.getNumSamples() - 1); }

    juce::AudioBuffer<float> in, out;
};

struct Fixture
{
    Fixture()
    {
        processor.setRouting (ChannelMap::identity (8));
        processor.setOutputMuted (false);
    }

    PassthroughProcessor processor;
    ChannelFxRack rack { processor, testFactory() };
};

} // namespace

class PluginChainTests final : public juce::UnitTest
{
public:
    PluginChainTests() : juce::UnitTest ("Plugin chains", "Engine") {}

    void runTest() override
    {
        beginTest ("ChannelMap::sendInputTo (input-centric routing)");
        {
            ChannelMap m;
            expect (m.sendInputTo (0, 16));
            expectEquals (m.getSource (16), 0);
            expectEquals (m.getFirstOutputFor (0), 16);
            expect (m.sendInputTo (0, 20));           // moves, does not duplicate
            expectEquals (m.getSource (16), ChannelMap::kUnmapped);
            expectEquals (m.getSource (20), 0);
            expect (m.sendInputTo (1, 20));           // input 1 joins output 20: now a mix of 0 + 1
            expectEquals (m.getFirstOutputFor (0), 20);
            expectEquals (m.getNumSources (20), 2);
            expect (m.sendInputTo (1, ChannelMap::kUnmapped));
            expectEquals (m.getNumSources (20), 1);
            expect (m.sendInputTo (0, ChannelMap::kUnmapped));
            expectEquals (m.getNumRoutedOutputs(), 0);
            expect (! m.sendInputTo (kMaxChannels, 0));
            expect (! m.sendInputTo (0, kMaxChannels));
        }

        beginTest ("mix bus: several channels sent to one output are summed (vocals -> 31, instruments -> 32)");
        {
            Fixture f;
            ChannelMap m;
            for (int ch : { 0, 1, 2 }) m.sendInputTo (ch, 6); // "vocals"
            for (int ch : { 3, 4 })    m.sendInputTo (ch, 7); // "instruments"
            f.processor.setRouting (m);
            f.rack.insertInstance (0, gainPlugin (0.5f));      // processing on one vocal before the mix
            Block b;
            b.run (f.processor);
            using test::inputDcValue;
            expectWithinAbsoluteError (b.outValue (6), inputDcValue (0) * 0.5f + inputDcValue (1) + inputDcValue (2), 1e-6f);
            expectWithinAbsoluteError (b.outValue (7), inputDcValue (3) + inputDcValue (4), 1e-6f);
            expectEquals (b.outValue (0), 0.0f);

            // JSON round trip keeps the mix
            juce::String err;
            auto parsed = ChannelMap::fromVar (juce::JSON::parse (juce::JSON::toString (m.toVar())), err);
            expect (parsed.has_value() && *parsed == m, err);
        }

        beginTest ("channel level: applied before the mix, ramped (no step), persisted");
        {
            Fixture f;
            ChannelMap m;
            m.sendInputTo (0, 6);
            m.sendInputTo (1, 6);
            f.processor.setRouting (m);
            using test::inputDcValue;
            Block b;
            b.run (f.processor);

            f.rack.setChannelGainDb (0, -6.0f);
            const float g = juce::Decibels::decibelsToGain (-6.0f);
            b.run (f.processor); // ramp block
            const float first = b.out.getSample (6, 0), last = b.outValue (6);
            const float start = inputDcValue (0) + inputDcValue (1), end = inputDcValue (0) * g + inputDcValue (1);
            expect (first < start && first > end, "ramp starts near the old level");
            expectWithinAbsoluteError (last, end, 1e-6f, "ramp ends at the new level");
            b.run (f.processor);
            expectWithinAbsoluteError (b.out.getSample (6, 0), end, 1e-6f, "steady after the ramp");

            f.rack.setChannelGainDb (1, -100.0f); // off
            b.run (f.processor);
            b.run (f.processor);
            expectWithinAbsoluteError (b.outValue (6), inputDcValue (0) * g, 1e-6f);

            auto saved = juce::JSON::parse (juce::JSON::toString (f.rack.toVar()));
            Fixture g2;
            g2.rack.restoreFromVar (saved);
            expectWithinAbsoluteError (g2.rack.getChannelGainDb (0), -6.0f, 1e-4f);
            expectEquals (g2.rack.getChannelGainDb (1), -100.0f);
            expectEquals (g2.processor.getChannelGain (1), 0.0f);

            long audioHeapOps = 0;
            for (int i = 0; i < 20; ++i)
            {
                f.rack.setChannelGainDb (0, (float) -i);    // control thread
                test::ScopedAllocationCounter counter;        // audio side only
                b.run (f.processor);
                audioHeapOps += counter.count();
            }
            expectEquals (audioHeapOps, 0L, "mixing with ramped level changes allocates nothing");
        }

        beginTest ("plugin on one channel processes only that channel");
        {
            Fixture f;
            expect (f.rack.insertInstance (2, gainPlugin (0.5f)).wasOk());
            Block b;
            b.run (f.processor);
            expectEquals (b.outValue (2), test::inputDcValue (2) * 0.5f);
            expectEquals (b.outValue (1), test::inputDcValue (1), "other channels dry");
            expectEquals (b.outValue (3), test::inputDcValue (3));
            expect (f.processor.getInputMeters().consume (2).peak == test::inputDcValue (2), "input meter is pre-plugin");
        }

        beginTest ("processed channel can be sent to another output");
        {
            Fixture f;
            ChannelMap m;
            m.sendInputTo (0, 5);
            f.processor.setRouting (m);
            expect (f.rack.insertInstance (0, gainPlugin (0.25f)).wasOk());
            Block b;
            b.run (f.processor);
            expectEquals (b.outValue (5), test::inputDcValue (0) * 0.25f);
            expectEquals (b.outValue (0), 0.0f);
        }

        beginTest ("chain order matters and movePlugin reorders");
        {
            Fixture f;
            f.rack.insertInstance (0, gainPlugin (0.5f));       // x*0.5
            f.rack.insertInstance (0, gainPlugin (1.0f, 0.1f)); // +0.1
            Block b;
            b.run (f.processor);
            const float x = test::inputDcValue (0);
            expectWithinAbsoluteError (b.outValue (0), x * 0.5f + 0.1f, 1e-6f);

            f.rack.movePlugin (0, 1, 0);
            b.run (f.processor);
            expectWithinAbsoluteError (b.outValue (0), (x + 0.1f) * 0.5f, 1e-6f);
            expectEquals (f.rack.getNumPlugins (0), 2);
        }

        beginTest ("plugin bypass and channel bypass are live");
        {
            Fixture f;
            f.rack.insertInstance (0, gainPlugin (0.5f));
            f.rack.insertInstance (0, gainPlugin (0.5f));
            const float x = test::inputDcValue (0);
            Block b;

            f.rack.setPluginBypassed (0, 1, true);
            b.run (f.processor);
            expectEquals (b.outValue (0), x * 0.5f);

            f.rack.setChannelBypassed (0, true);
            b.run (f.processor);
            expectEquals (b.outValue (0), x, "channel bypass = dry");
            expect (f.rack.isChannelBypassed (0));

            f.rack.setChannelBypassed (0, false);
            f.rack.setPluginBypassed (0, 1, false);
            b.run (f.processor);
            expectEquals (b.outValue (0), x * 0.25f);
        }

        beginTest ("removing a plugin restores the dry signal");
        {
            Fixture f;
            f.rack.insertInstance (0, gainPlugin (0.5f));
            Block b;
            b.run (f.processor);
            f.rack.removePlugin (0, 0);
            b.run (f.processor);
            expectEquals (b.outValue (0), test::inputDcValue (0));
            f.processor.collectGarbage();
        }

        beginTest ("stereo-only plugin: mono fed to both sides, outputs averaged");
        {
            Fixture f;
            expect (f.rack.insertInstance (0, std::make_unique<TestPlugin> ("st", 1.0f, 0.0f, TestPlugin::Kind::stereoOnly)).wasOk());
            expectEquals (f.rack.getSlot (0, 0)->numChannels, 2);
            Block b;
            b.run (f.processor);
            expectEquals (b.outValue (0), test::inputDcValue (0) * 0.5f); // (L + 0) / 2
        }

        beginTest ("mono-capable plugin is configured mono");
        {
            Fixture f;
            f.rack.insertInstance (0, gainPlugin (1.0f));
            expectEquals (f.rack.getSlot (0, 0)->numChannels, 1);
        }

        beginTest ("instruments (no audio input) are rejected");
        {
            Fixture f;
            auto r = f.rack.insertInstance (0, std::make_unique<TestPlugin> ("synth", 1.0f, 0.0f, TestPlugin::Kind::instrument));
            expect (r.failed());
            expect (r.getErrorMessage().contains ("not an effect"), r.getErrorMessage());
            expectEquals (f.rack.getNumPlugins (0), 0);
        }

        beginTest ("plugins are prepared before insertion and re-prepared on spec change");
        {
            Fixture f;
            f.rack.setProcessingSpec (48000.0, 64);
            const int before = TestPlugin::prepareCalls.load();
            f.rack.insertInstance (0, gainPlugin (1.0f));
            expectEquals (TestPlugin::prepareCalls.load(), before + 1);
            expectEquals (TestPlugin::lastPreparedRate.load(), 48000.0);
            f.rack.setProcessingSpec (48000.0, 128);
            expectEquals (TestPlugin::lastPreparedBlock.load(), 128);
        }

        beginTest ("chain latency is the sum of active plugins");
        {
            Fixture f;
            f.rack.insertInstance (0, std::make_unique<TestPlugin> ("a", 1.0f, 0.0f, TestPlugin::Kind::monoOrStereo, 64));
            f.rack.insertInstance (0, std::make_unique<TestPlugin> ("b", 1.0f, 0.0f, TestPlugin::Kind::monoOrStereo, 32));
            expectEquals (f.rack.getChainLatencySamples (0), 96);
            f.rack.setPluginBypassed (0, 0, true);
            expectEquals (f.rack.getChainLatencySamples (0), 32);
        }

        beginTest ("process with active chains performs no heap operations in LiveRig code");
        {
            Fixture f;
            for (int ch = 0; ch < 8; ++ch)
            {
                f.rack.insertInstance (ch, gainPlugin (0.9f));
                f.rack.insertInstance (ch, std::make_unique<TestPlugin> ("st", 1.0f, 0.0f, TestPlugin::Kind::stereoOnly));
            }
            Block b (8, 256);
            b.run (f.processor); // adopt snapshot
            f.processor.collectGarbage();
            test::ScopedAllocationCounter counter;
            for (int i = 0; i < 50; ++i)
                b.run (f.processor);
            expectEquals (counter.count(), 0L);
        }

        beginTest ("blocks larger than prepared: chain skipped (dry), counted, never garbage");
        {
            Fixture f;
            f.processor.prepare (64);
            f.rack.insertInstance (0, gainPlugin (0.5f));
            Block b (8, 128);
            b.run (f.processor);
            expectEquals (b.outValue (0), test::inputDcValue (0));
            expectEquals ((int) f.processor.getChainSkippedBlockCount(), 1);
        }

        beginTest ("persistence: names, bypass, chain order, plugin state; missing plugins reported");
        {
            juce::var saved;
            {
                Fixture f;
                f.rack.setChannelName (3, "Voce 1");
                f.rack.setChannelBypassed (3, true);
                f.rack.insertInstance (3, std::make_unique<TestPlugin> ("eq", 0.7f));
                f.rack.insertInstance (3, std::make_unique<TestPlugin> ("comp", 0.3f));
                f.rack.setPluginBypassed (3, 1, true);
                saved = juce::JSON::parse (juce::JSON::toString (f.rack.toVar())); // through real JSON
            }

            Fixture g;
            juce::StringArray errors { "not called" };
            g.rack.restoreFromVar (saved, [&errors] (juce::StringArray e) { errors = e; });
            expect (errors.isEmpty(), errors.joinIntoString ("; "));
            expectEquals (g.rack.getChannelName (3), juce::String ("Voce 1"));
            expect (g.rack.isChannelBypassed (3));
            expectEquals (g.rack.getNumPlugins (3), 2);
            expectEquals (g.rack.getSlot (3, 0)->plugin->getName(), juce::String ("eq"));
            expectEquals (dynamic_cast<TestPlugin*> (g.rack.getSlot (3, 0)->plugin.get())->gain.load(), 0.7f, "state restored");
            expect (! g.rack.getSlot (3, 0)->bypassed.load());
            expect (g.rack.getSlot (3, 1)->bypassed.load());

            // A plugin that is no longer installed: reported, the rest still loads.
            auto arr = saved.getArray();
            auto* firstPlugin = (*arr)[0]["plugins"].getArray();
            auto xml = juce::parseXML ((*firstPlugin)[0]["description"].toString());
            xml->setAttribute ("name", "missing-eq");
            (*firstPlugin)[0].getDynamicObject()->setProperty ("description", xml->toString());
            g.rack.restoreFromVar (saved, [&errors] (juce::StringArray e) { errors = e; });
            expectEquals (errors.size(), 1);
            expect (errors[0].contains ("missing-eq"), errors[0]);
            expectEquals (g.rack.getNumPlugins (3), 1);
        }

        beginTest ("plugin removed while a device streams is destroyed on the message thread");
        {
            TestPlugin::destroyedOffMessageThread = false;
            const int liveBefore = TestPlugin::live.load();
            {
                juce::AudioDeviceManager dm;
                auto t = std::make_unique<test::VirtualDeviceType>();
                auto* type = t.get();
                type->plug ({ "Qu-32 (virtual)" });
                dm.addAudioDeviceType (std::move (t));
                dm.setCurrentAudioDeviceType ("Virtual", false);
                dm.closeAudioDevice();

                AudioEngine engine (dm);
                ChannelFxRack rack (engine.getProcessor(), testFactory());
                engine.onPrepareProcessing = [&rack] (double sr, int bs) { rack.setProcessingSpec (sr, bs); };

                engine.setRouting (ChannelMap::splitInputsToOutputs (0, 16, 16));
                EngineConfig c;
                c.deviceType = "Virtual";
                c.inputDevice = c.outputDevice = "Qu-32 (virtual)";
                c.bufferSize = 32;
                c.startMuted = false;
                expect (engine.open (c).wasOk());
                expectEquals (TestPlugin::lastPreparedBlock.load(), 64, "nothing to prepare yet: previous value kept");

                rack.insertInstance (0, gainPlugin (0.5f));
                auto obs = type->observations ("Qu-32 (virtual)");
                auto waitBlocks = [&] (int n)
                {
                    const auto target = obs->callbacks.load() + (std::uint64_t) n;
                    for (int i = 0; i < 1000 && obs->callbacks.load() < target; ++i)
                        std::this_thread::sleep_for (std::chrono::milliseconds (2));
                };
                waitBlocks (10);
                expectEquals (obs->lastOutput[16].load(), test::inputDcValue (0) * 0.5f, "processed ch1 arrives on out 17");
                expectEquals (obs->allocationsInCallback.load(), 0L);

                for (int i = 0; i < 20; ++i) // churn while streaming
                {
                    rack.insertInstance (1, gainPlugin (0.5f));
                    rack.removePlugin (1, 0);
                    engine.poll();
                }
                rack.removePlugin (0, 0);
                waitBlocks (10);
                engine.poll();
                expectEquals (obs->lastOutput[16].load(), test::inputDcValue (0), "dry again");

                // Reopen at another buffer size: plugins re-prepared while closed.
                rack.insertInstance (0, gainPlugin (0.5f));
                c.bufferSize = 128;
                expect (engine.open (c).wasOk());
                expectEquals (TestPlugin::lastPreparedBlock.load(), 128);
                engine.close();
            }
            expectEquals (TestPlugin::live.load(), liveBefore, "every plugin freed");
            expect (! TestPlugin::destroyedOffMessageThread.load(), "no plugin destroyed on the audio thread");
        }
    }
};

static PluginChainTests pluginChainTests;
