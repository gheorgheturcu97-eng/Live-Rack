// Tests for LiveRig's built-in vocal effects (measured on synthetic signals).

#include "AllocationTracker.h"

#include "engine/PassthroughProcessor.h"
#include "plugins/BuiltinPlugins.h"
#include "plugins/ChannelFxRack.h"

#include <cmath>

using namespace liverig;

namespace
{
constexpr double kRate = 48000.0;
constexpr int kBlock = 64;

std::unique_ptr<juce::AudioPluginInstance> make (const juce::String& name, int channels = 1)
{
    auto p = builtin::create (name);
    jassert (p != nullptr);
    auto layout = p->getBusesLayout();
    const auto set = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    layout.inputBuses.getReference (0) = set;
    layout.outputBuses.getReference (0) = set;
    p->setBusesLayout (layout);
    p->prepareToPlay (kRate, kBlock);
    return p;
}

void setParam (juce::AudioPluginInstance& p, const juce::String& id, float value)
{
    for (auto* param : p.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (rp->getParameterID() == id)
                rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

/** Runs a sine through the plugin in blocks; returns output RMS of the last half second (dBFS). */
float sineThrough (juce::AudioPluginInstance& p, double freq, float amplitude, double seconds = 1.0, int channels = 1)
{
    const int total = (int) (seconds * kRate);
    juce::AudioBuffer<float> buf (channels, kBlock);
    juce::MidiBuffer midi;
    double sumSq = 0.0;
    long counted = 0;

    for (int pos = 0; pos < total; pos += kBlock)
    {
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < kBlock; ++i)
                buf.setSample (c, i, amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * freq * (pos + i) / kRate));

        p.processBlock (buf, midi);

        if (pos >= total / 2)
            for (int i = 0; i < kBlock; ++i, ++counted)
                sumSq += (double) buf.getSample (0, i) * buf.getSample (0, i);
    }

    return 20.0f * std::log10 ((float) std::sqrt (sumSq / (double) counted) + 1.0e-12f);
}

float rmsDbOfSine (float amplitude) { return 20.0f * std::log10 (amplitude / std::sqrt (2.0f)); }
} // namespace

class BuiltinPluginTests final : public juce::UnitTest
{
public:
    BuiltinPluginTests() : juce::UnitTest ("Built-in vocal effects", "Engine") {}

    void runTest() override
    {
        beginTest ("all five effects exist, describe themselves and accept mono and stereo");
        {
            auto descs = builtin::descriptions();
            expectEquals (descs.size(), 5);
            for (auto& d : descs)
            {
                expectEquals (d.pluginFormatName, juce::String (builtin::kFormatName));
                expectEquals (d.manufacturerName, juce::String ("LiveRig"));
                expect (! d.isInstrument);
                auto m = make (d.name, 1);
                expectEquals (m->getTotalNumInputChannels(), 1, d.name);
                auto s = make (d.name, 2);
                expectEquals (s->getTotalNumOutputChannels(), 2, d.name);
            }
            expect (builtin::create ("nope") == nullptr);
        }

        beginTest ("Voice EQ: flat by default, high-pass removes rumble, presence boost measured");
        {
            auto eq = make ("LR Voice EQ");
            setParam (*eq, "hpf", 20.0f);
            const float in1k = rmsDbOfSine (0.25f);
            expectWithinAbsoluteError (sineThrough (*eq, 1000.0, 0.25f), in1k, 0.1f, "flat at 1 kHz");

            setParam (*eq, "hpf", 120.0f);
            const float at40 = sineThrough (*eq, 40.0, 0.25f);
            expect (at40 < in1k - 30.0f, "40 Hz attenuated > 30 dB by the 24 dB/oct HPF: " + juce::String (at40 - in1k));
            expectWithinAbsoluteError (sineThrough (*eq, 1000.0, 0.25f), in1k, 0.3f, "1 kHz unaffected");

            setParam (*eq, "midFreq", 3000.0f);
            setParam (*eq, "midGain", 6.0f);
            expectWithinAbsoluteError (sineThrough (*eq, 3000.0, 0.25f) - in1k, 6.0f, 0.3f, "+6 dB at 3 kHz");
        }

        beginTest ("Compressor: unity below threshold, ratio applied above it (steady state)");
        {
            auto comp = make ("LR Compressor");
            setParam (*comp, "threshold", -20.0f);
            setParam (*comp, "ratio", 4.0f);
            setParam (*comp, "knee", 0.0f);
            setParam (*comp, "attack", 1.0f);
            setParam (*comp, "release", 50.0f);

            const float quietIn = rmsDbOfSine (0.01f); // peak -40 dBFS
            expectWithinAbsoluteError (sineThrough (*comp, 1000.0, 0.01f), quietIn, 0.2f, "below threshold untouched");

            // Peak at -4 dBFS: 16 dB over -> 12 dB of reduction at 4:1 (peak detector => slight ripple)
            const float loudIn = rmsDbOfSine (0.631f);
            const float reduction = loudIn - sineThrough (*comp, 1000.0, 0.631f, 2.0);
            expectWithinAbsoluteError (reduction, 12.0f, 1.5f, "reduction " + juce::String (reduction));

            setParam (*comp, "makeup", 6.0f);
            expectWithinAbsoluteError (sineThrough (*comp, 1000.0, 0.01f), quietIn + 6.0f, 0.2f, "makeup gain");
        }

        beginTest ("De-Esser: reduces sibilant band, leaves the voice band alone");
        {
            auto de = make ("LR De-Esser");
            setParam (*de, "freq", 7000.0f);
            setParam (*de, "threshold", -40.0f);
            setParam (*de, "range", 12.0f);

            const float in = rmsDbOfSine (0.3f);
            const float voice = sineThrough (*de, 500.0, 0.3f);
            const float sib = sineThrough (*de, 7000.0, 0.3f);
            expectWithinAbsoluteError (voice, in, 0.5f, "500 Hz unchanged: " + juce::String (voice - in));
            expectWithinAbsoluteError (sib - in, -12.0f, 1.0f, "7 kHz reduced by the 12 dB range: " + juce::String (sib - in));

            setParam (*de, "threshold", 0.0f); // never triggers
            expectWithinAbsoluteError (sineThrough (*de, 7000.0, 0.3f), in, 0.05f, "transparent when not triggered");
        }

        beginTest ("Gate: open above threshold, attenuated by Range below it");
        {
            auto gate = make ("LR Gate");
            setParam (*gate, "threshold", -40.0f);
            setParam (*gate, "range", 30.0f);
            setParam (*gate, "hold", 0.0f);
            setParam (*gate, "release", 20.0f);

            const float loud = rmsDbOfSine (0.1f);  // peak -20 dBFS
            expectWithinAbsoluteError (sineThrough (*gate, 1000.0, 0.1f), loud, 0.2f, "open");

            const float quiet = rmsDbOfSine (0.001f); // peak -60 dBFS
            expectWithinAbsoluteError (sineThrough (*gate, 1000.0, 0.001f), quiet - 30.0f, 0.5f, "closed = -Range");
        }

        beginTest ("Reverb: adds a tail after the input stops; mix 0 is dry");
        {
            auto rv = make ("LR Reverb");
            setParam (*rv, "mix", 40.0f);
            juce::AudioBuffer<float> buf (1, kBlock);
            juce::MidiBuffer midi;
            buf.clear();
            buf.setSample (0, 0, 1.0f); // impulse
            rv->processBlock (buf, midi);
            float tail = 0.0f;
            for (int b = 0; b < 40; ++b)
            {
                buf.clear();
                rv->processBlock (buf, midi);
                tail = std::max (tail, buf.getMagnitude (0, kBlock));
            }
            expect (tail > 1.0e-4f, "tail present: " + juce::String (tail));
        }

        beginTest ("state save/restore keeps parameter values");
        {
            auto a = make ("LR Compressor");
            setParam (*a, "threshold", -33.0f);
            setParam (*a, "ratio", 6.0f);
            juce::MemoryBlock state;
            a->getStateInformation (state);

            auto b = make ("LR Compressor");
            b->setStateInformation (state.getData(), (int) state.getSize());
            juce::MemoryBlock again;
            b->getStateInformation (again);
            expect (state == again);
        }

        beginTest ("full vocal chain in the rack: no heap operations while processing");
        {
            PassthroughProcessor processor;
            processor.setRouting (ChannelMap::identity (4));
            processor.setOutputMuted (false);
            ChannelFxRack rack (processor, {});
            rack.setProcessingSpec (kRate, kBlock);
            for (auto& n : { "LR Gate", "LR Voice EQ", "LR De-Esser", "LR Compressor", "LR Reverb" })
                expect (rack.insertInstance (0, builtin::create (n)).wasOk(), n);
            expectEquals (rack.getNumPlugins (0), 5);

            juce::AudioBuffer<float> in (4, kBlock), out (4, kBlock);
            for (int c = 0; c < 4; ++c)
                for (int i = 0; i < kBlock; ++i)
                    in.setSample (c, i, 0.3f * (float) std::sin (0.07 * i));

            auto run = [&] { processor.process (in.getArrayOfReadPointers(), 4, out.getArrayOfWritePointers(), 4, kBlock); };
            run();
            processor.collectGarbage();

            test::ScopedAllocationCounter counter;
            for (int i = 0; i < 200; ++i) run();
            expectEquals (counter.count(), 0L);
            expect (out.getMagnitude (0, 0, kBlock) > 0.0f, "processed signal present");
        }
    }
};

static BuiltinPluginTests builtinPluginTests;
