// Unit tests: routing table, RT exchange, meters, performance monitor,
// passthrough processor, configuration and persistence, device discovery.

#include "AllocationTracker.h"

#include "engine/ChannelMap.h"
#include "engine/DeviceDiscovery.h"
#include "engine/EngineConfig.h"
#include "engine/MeterBank.h"
#include "engine/MeterMath.h"
#include "engine/PassthroughProcessor.h"
#include "engine/PerformanceMonitor.h"
#include "engine/RtExchange.h"
#include "session/SettingsStore.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <limits>
#include <thread>

using namespace liverig;

//==============================================================================
class ChannelMapTests final : public juce::UnitTest
{
public:
    ChannelMapTests() : juce::UnitTest ("ChannelMap", "Engine") {}

    void runTest() override
    {
        beginTest ("default map is fully unrouted");
        {
            ChannelMap m;
            expectEquals (m.getNumRoutedOutputs(), 0);
            for (int o = 0; o < kMaxChannels; ++o)
                expectEquals (m.getSource (o), ChannelMap::kUnmapped);
        }

        beginTest ("identity");
        {
            auto m = ChannelMap::identity (32);
            expectEquals (m.getNumRoutedOutputs(), 32);
            expectEquals (m.getSource (0), 0);
            expectEquals (m.getSource (31), 31);
            expectEquals (m.getSource (32), ChannelMap::kUnmapped);
            expectEquals (ChannelMap::identity (1000).getNumRoutedOutputs(), kMaxChannels);
            expectEquals (ChannelMap::identity (-3).getNumRoutedOutputs(), 0);
        }

        beginTest ("QU-32 split layout: inputs 1-16 -> outputs 17-32, nothing else routed");
        {
            auto m = ChannelMap::splitInputsToOutputs (0, 16, 16);
            expectEquals (m.getNumRoutedOutputs(), 16);
            for (int o = 0; o < 16; ++o)
                expectEquals (m.getSource (o), ChannelMap::kUnmapped, "outputs 1-16 silent");
            for (int k = 0; k < 16; ++k)
                expectEquals (m.getSource (16 + k), k);
            for (int o = 0; o < kMaxChannels; ++o)
                expect (m.getSource (o) != o, "no output fed by the same-numbered input (no USB self-loop)");
            expect (m.validateAgainst (32, 32).isEmpty());
            expectEquals (ChannelMap::splitInputsToOutputs (60, 0, 16).getNumRoutedOutputs(), 4, "clipped at range end");
        }

        beginTest ("new settings default to every output silent");
        expectEquals (AppSettings().routing.getNumRoutedOutputs(), 0);

        beginTest ("setSource range checks leave map unchanged");
        {
            auto m = ChannelMap::identity (4);
            const auto before = m;
            expect (! m.setSource (-1, 0));
            expect (! m.setSource (kMaxChannels, 0));
            expect (! m.setSource (0, kMaxChannels));
            expect (! m.setSource (0, -2));
            expect (m == before);
            expect (m.setSource (0, 3));
            expectEquals (m.getSource (0), 3);
            expect (m.setSource (0, ChannelMap::kUnmapped));
            expectEquals (m.getSource (0), ChannelMap::kUnmapped);
            expectEquals (m.getSource (-5), ChannelMap::kUnmapped);
        }

        beginTest ("validation against device channel counts");
        {
            auto m = ChannelMap::identity (32);
            expect (m.validateAgainst (32, 32).isEmpty());
            expectEquals (m.validateAgainst (2, 2).size(), 60); // 30 bad outputs + 30 bad inputs
            ChannelMap single;
            single.setSource (0, 5);
            expectEquals (single.validateAgainst (4, 2).size(), 1);
        }

        beginTest ("JSON round trip and rejection of bad data");
        {
            ChannelMap m;
            m.setSource (0, 1);
            m.setSource (1, 0);
            m.setSource (31, 31);

            juce::String err;
            auto parsed = ChannelMap::fromVar (juce::JSON::parse (juce::JSON::toString (m.toVar())), err);
            expect (parsed.has_value(), err);
            expect (*parsed == m);

            expect (! ChannelMap::fromVar (juce::JSON::parse ("{}"), err).has_value());
            expect (! ChannelMap::fromVar (juce::JSON::parse (R"({"routes":[{"output":0}]})"), err).has_value());
            expect (! ChannelMap::fromVar (juce::JSON::parse (R"({"routes":[{"output":99,"input":0}]})"), err).has_value());
        }
    }
};

//==============================================================================
class RtExchangeTests final : public juce::UnitTest
{
public:
    RtExchangeTests() : juce::UnitTest ("RtExchange", "Engine") {}

    struct Snapshot
    {
        static inline std::atomic<int> live { 0 };
        explicit Snapshot (int v) { values.fill (v); ++live; }
        ~Snapshot() { --live; }
        std::array<int, 64> values;
    };

    void runTest() override
    {
        beginTest ("acquire adopts newest snapshot; superseded pending is freed");
        {
            {
                RtExchange<Snapshot> ex (std::make_unique<Snapshot> (1));
                expectEquals (ex.acquire().values[0], 1);

                ex.publish (std::make_unique<Snapshot> (2));
                ex.publish (std::make_unique<Snapshot> (3)); // 2 never seen -> freed by publish
                expectEquals (Snapshot::live.load(), 2);

                expectEquals (ex.acquire().values[0], 3);
                expect (! ex.hasPending());
                expectEquals (ex.collectGarbage(), 1); // snapshot 1 retired
                expectEquals (Snapshot::live.load(), 1);
            }
            expectEquals (Snapshot::live.load(), 0);
        }

        beginTest ("acquire performs no heap operations");
        {
            RtExchange<Snapshot> ex (std::make_unique<Snapshot> (0));
            for (int i = 1; i <= 10; ++i)
            {
                ex.publish (std::make_unique<Snapshot> (i));
                test::ScopedAllocationCounter counter;
                const auto& s = ex.acquire();
                expectEquals (counter.count(), 0L);
                expectEquals (s.values[63], i);
            }
            ex.collectGarbage();
        }

        beginTest ("full retire ring defers adoption instead of blocking or allocating");
        {
            RtExchange<Snapshot, 2> ex (std::make_unique<Snapshot> (0));
            ex.publish (std::make_unique<Snapshot> (1)); expectEquals (ex.acquire().values[0], 1);
            ex.publish (std::make_unique<Snapshot> (2)); expectEquals (ex.acquire().values[0], 2);
            ex.publish (std::make_unique<Snapshot> (3));
            expectEquals (ex.acquire().values[0], 2, "ring full: keeps current");
            expect (ex.hasPending());
            ex.collectGarbage();
            expectEquals (ex.acquire().values[0], 3, "after GC the update is adopted");
        }
        expectEquals (Snapshot::live.load(), 0);

        beginTest ("concurrent stress: snapshots always internally consistent, no leaks");
        {
            {
                RtExchange<Snapshot> ex (std::make_unique<Snapshot> (0));
                std::atomic<bool> done { false };
                std::atomic<long> torn { 0 }, reads { 0 };

                std::thread audio ([&]
                {
                    while (! done.load())
                    {
                        const auto& s = ex.acquire();
                        const int v = s.values[0];
                        for (int x : s.values)
                            if (x != v) ++torn;
                        ++reads;
                    }
                });

                // Make sure the reader is actually running (2-core CI machines
                // may not schedule it before the writer finishes otherwise).
                while (reads.load() == 0)
                    std::this_thread::yield();

                for (int i = 1; i <= 20000; ++i)
                {
                    ex.publish (std::make_unique<Snapshot> (i));
                    if (i % 7 == 0) ex.collectGarbage();
                }

                const long readsAtEnd = reads.load();
                while (reads.load() < readsAtEnd + 100)
                    std::this_thread::yield();

                done = true;
                audio.join();
                ex.collectGarbage();

                expectEquals (torn.load(), 0L);
                expect (reads.load() > 0);
                logMessage ("  audio-thread reads during stress: " + juce::String (reads.load()));
            }
            expectEquals (Snapshot::live.load(), 0, "every snapshot freed");
        }
    }
};

//==============================================================================
class MeterTests final : public juce::UnitTest
{
public:
    MeterTests() : juce::UnitTest ("Meters", "Engine") {}

    void runTest() override
    {
        beginTest ("peak and RMS of a block");
        {
            MeterBank bank;
            std::vector<float> data (64, 0.0f);
            data[10] = -0.5f;
            data[20] = 0.25f;
            bank.capture (3, data.data(), (int) data.size());
            auto r = bank.consume (3);
            expectWithinAbsoluteError (r.peak, 0.5f, 1e-7f);
            expectWithinAbsoluteError (r.rms, std::sqrt ((0.25f + 0.0625f) / 64.0f), 1e-6f);
            expect (! r.clipped);

            auto again = bank.consume (3);
            expectEquals (again.peak, 0.0f, "consume resets peak");
        }

        beginTest ("max peak is held across blocks until consumed");
        {
            MeterBank bank;
            float a[4] = { 0.9f, 0, 0, 0 }, b[4] = { 0.1f, 0, 0, 0 };
            bank.capture (0, a, 4);
            bank.capture (0, b, 4);
            expectWithinAbsoluteError (bank.consume (0).peak, 0.9f, 1e-7f);
        }

        beginTest ("sine RMS is peak / sqrt(2)");
        {
            MeterBank bank;
            std::vector<float> sine (480);
            for (size_t i = 0; i < sine.size(); ++i)
                sine[i] = 0.5f * std::sin (juce::MathConstants<float>::twoPi * (float) i / 48.0f);
            bank.capture (0, sine.data(), (int) sine.size());
            expectWithinAbsoluteError (bank.consume (0).rms, 0.5f / std::sqrt (2.0f), 1e-4f);
        }

        beginTest ("clip detection is sticky, NaN/Inf count as clip");
        {
            MeterBank bank;
            float full[2] = { 1.0f, 0.0f };
            bank.capture (1, full, 2);
            expect (bank.consume (1).clipped);
            expect (bank.consume (1).clipped, "sticky");
            bank.resetClip (1);
            expect (! bank.isClipped (1));

            float almost[1] = { 8388607.0f / 8388608.0f }; // 24-bit full scale
            bank.capture (2, almost, 1);
            expect (bank.isClipped (2));

            float nan[1] = { std::numeric_limits<float>::quiet_NaN() };
            bank.capture (4, nan, 1);
            expect (bank.isClipped (4));
            float inf[1] = { std::numeric_limits<float>::infinity() };
            bank.capture (5, inf, 1);
            expect (bank.isClipped (5));

            float justUnder[1] = { 0.999f };
            bank.capture (6, justUnder, 1);
            expect (! bank.isClipped (6));
            bank.resetAllClips();
            expect (! bank.isClipped (2) && ! bank.isClipped (4));
        }

        beginTest ("invalid channels and buffers are ignored safely");
        {
            MeterBank bank;
            float d[1] = { 1.0f };
            bank.capture (-1, d, 1);
            bank.capture (kMaxChannels, d, 1);
            bank.capture (0, nullptr, 10);
            bank.capture (0, d, 0);
            expectEquals (bank.consume (0).peak, 0.0f);
            expectEquals (bank.consume (kMaxChannels).peak, 0.0f);
        }

        beginTest ("capture performs no heap operations");
        {
            MeterBank bank;
            std::vector<float> data (256, 0.3f);
            test::ScopedAllocationCounter counter;
            for (int ch = 0; ch < kMaxChannels; ++ch)
                bank.capture (ch, data.data(), 256);
            expectEquals (counter.count(), 0L);
        }

        beginTest ("dB conversion");
        {
            expectWithinAbsoluteError (meter::gainToDb (1.0f), 0.0f, 1e-6f);
            expectWithinAbsoluteError (meter::gainToDb (0.5f), -6.0206f, 1e-3f);
            expectEquals (meter::gainToDb (0.0f), meter::kFloorDb);
            expectEquals (meter::gainToDb (-1.0f), meter::kFloorDb);
            expectEquals (meter::gainToDb (std::numeric_limits<float>::quiet_NaN()), meter::kFloorDb);
            expectEquals (meter::dbToProportion (-60.0f), 0.0f);
            expectEquals (meter::dbToProportion (0.0f), 1.0f);
            expectWithinAbsoluteError (meter::dbToProportion (-30.0f), 0.5f, 1e-6f);
        }

        beginTest ("ballistics: instant attack, fall rate, peak hold");
        {
            meter::Ballistics b ({ 24.0f, 1.0f, 12.0f });
            b.update (1.0f, 0.0f);
            expectWithinAbsoluteError (b.getLevelDb(), 0.0f, 1e-5f);
            expectWithinAbsoluteError (b.getPeakHoldDb(), 0.0f, 1e-5f);

            b.update (0.0f, 0.5f); // falls 12 dB; hold has 0.5 s left
            expectWithinAbsoluteError (b.getLevelDb(), -12.0f, 1e-4f);
            expectWithinAbsoluteError (b.getPeakHoldDb(), 0.0f, 1e-5f);

            b.update (0.0f, 1.0f); // hold expires after 0.5 s, then falls 0.5 s * 12 dB/s
            expectWithinAbsoluteError (b.getLevelDb(), -36.0f, 1e-4f);
            expectWithinAbsoluteError (b.getPeakHoldDb(), -6.0f, 1e-4f);

            for (int i = 0; i < 100; ++i) b.update (0.0f, 0.1f);
            expectEquals (b.getLevelDb(), meter::kFloorDb);
            expectEquals (b.getPeakHoldDb(), meter::kFloorDb);
        }
    }
};

//==============================================================================
class PerformanceMonitorTests final : public juce::UnitTest
{
public:
    PerformanceMonitorTests() : juce::UnitTest ("PerformanceMonitor", "Engine") {}

    void runTest() override
    {
        constexpr std::int64_t ms = 1000000;

        beginTest ("load is processing time over buffer period");
        {
            PerformanceMonitor pm;
            pm.prepare (48000.0);
            // 48 samples @ 48 kHz = 1 ms period; 0.25 ms processing = 25 %.
            pm.recordCallback (10 * ms, 10 * ms + ms / 4, 48);
            auto s = pm.getSnapshot();
            expectEquals ((int) s.callbacks, 1);
            expectWithinAbsoluteError (s.loadLast, 0.25f, 1e-5f);
            expectWithinAbsoluteError (s.loadPeak, 0.25f, 1e-5f);
        }

        beginTest ("timing anomalies counted only beyond 1.5 periods");
        {
            PerformanceMonitor pm;
            pm.prepare (48000.0);
            std::int64_t t = 1 * ms;
            pm.recordCallback (t, t + 1000, 48);
            t += ms;            pm.recordCallback (t, t + 1000, 48); // on time
            t += ms + ms / 4;   pm.recordCallback (t, t + 1000, 48); // 1.25 periods: ok
            t += 2 * ms;        pm.recordCallback (t, t + 1000, 48); // 2 periods: anomaly
            auto s = pm.getSnapshot();
            expectEquals ((int) s.timingAnomalies, 1);
            expectWithinAbsoluteError (s.maxIntervalMs, 2.0, 1e-9);

            pm.resetPeaks();
            expectEquals (pm.getSnapshot().maxIntervalMs, 0.0);
            pm.reset();
            expectEquals ((int) pm.getSnapshot().callbacks, 0);
        }

        beginTest ("recordCallback performs no heap operations");
        {
            PerformanceMonitor pm;
            pm.prepare (48000.0);
            test::ScopedAllocationCounter counter;
            for (int i = 0; i < 1000; ++i)
            {
                const auto t0 = PerformanceMonitor::nowNs();
                pm.recordCallback (t0, PerformanceMonitor::nowNs(), 64);
            }
            expectEquals (counter.count(), 0L);
        }
    }
};

//==============================================================================
class PassthroughProcessorTests final : public juce::UnitTest
{
public:
    PassthroughProcessorTests() : juce::UnitTest ("PassthroughProcessor", "Engine") {}

    struct Buffers
    {
        Buffers (int numIn, int numOut, int numSamples)
            : in (numIn, numSamples), out (numOut, numSamples)
        {
            juce::Random rng (1234);
            for (int c = 0; c < numIn; ++c)
                for (int n = 0; n < numSamples; ++n)
                    in.setSample (c, n, rng.nextFloat() * 1.8f - 0.9f);
            out.clear();
            for (int c = 0; c < numOut; ++c)
                juce::FloatVectorOperations::fill (out.getWritePointer (c), 0.777f, numSamples); // stale data
        }

        void run (PassthroughProcessor& p)
        {
            p.process (in.getArrayOfReadPointers(), in.getNumChannels(),
                       out.getArrayOfWritePointers(), out.getNumChannels(), out.getNumSamples());
        }

        bool outputEqualsInput (int o, int i) const
        {
            for (int n = 0; n < out.getNumSamples(); ++n)
                if (out.getSample (o, n) != in.getSample (i, n)) return false;
            return true;
        }

        bool outputSilent (int o) const
        {
            for (int n = 0; n < out.getNumSamples(); ++n)
                if (out.getSample (o, n) != 0.0f) return false;
            return true;
        }

        juce::AudioBuffer<float> in, out;
    };

    void runTest() override
    {
        beginTest ("starts muted: all outputs written as silence");
        {
            PassthroughProcessor p;
            p.setRouting (ChannelMap::identity (32));
            Buffers b (32, 32, 64);
            b.run (p);
            for (int o = 0; o < 32; ++o)
                expect (b.outputSilent (o));
        }

        beginTest ("identity passthrough is sample exact for 32 channels at 32/64/128/256");
        {
            for (int size : { 32, 64, 128, 256 })
            {
                PassthroughProcessor p;
                p.setRouting (ChannelMap::identity (32));
                p.setOutputMuted (false);
                Buffers b (32, 32, size);
                b.run (p);
                bool allEqual = true;
                for (int c = 0; c < 32; ++c)
                    allEqual &= b.outputEqualsInput (c, c);
                expect (allEqual, "buffer " + juce::String (size));
            }
        }

        beginTest ("custom routing, fan-out and unrouted outputs");
        {
            PassthroughProcessor p;
            ChannelMap m;
            m.setSource (0, 5);
            m.setSource (1, 5); // same input to two outputs
            m.setSource (2, 0);
            p.setRouting (m);
            p.setOutputMuted (false);
            Buffers b (8, 4, 64);
            b.run (p);
            expect (b.outputEqualsInput (0, 5));
            expect (b.outputEqualsInput (1, 5));
            expect (b.outputEqualsInput (2, 0));
            expect (b.outputSilent (3), "unrouted output cleared, not left stale");
        }

        beginTest ("routes beyond the device's channel counts are silent");
        {
            PassthroughProcessor p;
            ChannelMap m;
            m.setSource (0, 7); // device only has 2 inputs
            p.setRouting (m);
            p.setOutputMuted (false);
            Buffers b (2, 2, 64);
            b.run (p);
            expect (b.outputSilent (0));
        }

        beginTest ("routing change takes effect on the next block");
        {
            PassthroughProcessor p;
            p.setRouting (ChannelMap::identity (4));
            p.setOutputMuted (false);
            Buffers b (4, 4, 64);
            b.run (p);
            expect (b.outputEqualsInput (0, 0));

            ChannelMap swapped = ChannelMap::identity (4);
            swapped.setSource (0, 1);
            swapped.setSource (1, 0);
            p.setRouting (swapped);
            b.run (p);
            expect (b.outputEqualsInput (0, 1));
            expect (b.outputEqualsInput (1, 0));
            p.collectGarbage();
        }

        beginTest ("mute silences outputs; output meters show silence, input meters still read");
        {
            PassthroughProcessor p;
            p.setRouting (ChannelMap::identity (2));
            p.setOutputMuted (true);
            Buffers b (2, 2, 64);
            b.run (p);
            expect (b.outputSilent (0) && b.outputSilent (1));
            expect (p.getInputMeters().consume (0).peak > 0.0f);
            expectEquals (p.getOutputMeters().consume (0).peak, 0.0f);
        }

        beginTest ("aliased in/out buffers: swap routing still correct");
        {
            PassthroughProcessor p;
            p.prepare (64);
            ChannelMap swapped;
            swapped.setSource (0, 1);
            swapped.setSource (1, 0);
            p.setRouting (swapped);
            p.setOutputMuted (false);

            juce::AudioBuffer<float> io (2, 64);
            juce::FloatVectorOperations::fill (io.getWritePointer (0), 0.1f, 64);
            juce::FloatVectorOperations::fill (io.getWritePointer (1), 0.2f, 64);
            p.process (io.getArrayOfReadPointers(), 2, io.getArrayOfWritePointers(), 2, 64);
            expectEquals (io.getSample (0, 63), 0.2f);
            expectEquals (io.getSample (1, 63), 0.1f);
            expectEquals ((int) p.getSilencedBlockCount(), 0);

            // Larger than prepared scratch: must output silence, never garbage.
            juce::AudioBuffer<float> big (2, 128);
            juce::FloatVectorOperations::fill (big.getWritePointer (0), 0.1f, 128);
            p.process (big.getArrayOfReadPointers(), 2, big.getArrayOfWritePointers(), 2, 128);
            expectEquals (big.getSample (0, 0), 0.0f);
            expectEquals ((int) p.getSilencedBlockCount(), 1);
        }

        beginTest ("null channel pointers, zero channels and zero samples are safe");
        {
            PassthroughProcessor p;
            p.setRouting (ChannelMap::identity (2));
            p.setOutputMuted (false);
            float o0[16], o1[16];
            std::fill (std::begin (o0), std::end (o0), 0.5f);
            std::fill (std::begin (o1), std::end (o1), 0.5f);
            float in0[16] = {};
            const float* ins[2] = { in0, nullptr };
            float* outs[2] = { o0, o1 };
            p.process (ins, 2, outs, 2, 16);
            expectEquals (o1[0], 0.0f, "null input -> silence");
            p.process (nullptr, 0, outs, 2, 16);
            expectEquals (o0[0], 0.0f);
            p.process (ins, 2, outs, 2, 0);
            p.process (ins, 2, nullptr, 0, 16);
        }

        beginTest ("process (incl. routing adoption) performs no heap operations");
        {
            PassthroughProcessor p;
            p.setOutputMuted (false);
            Buffers b (32, 32, 64);
            for (int i = 0; i < 20; ++i)
            {
                ChannelMap m = ChannelMap::identity (32);
                m.setSource (0, i % 32);
                p.setRouting (m);
                test::ScopedAllocationCounter counter;
                b.run (p);
                expectEquals (counter.count(), 0L);
                p.collectGarbage();
            }
        }
    }
};

//==============================================================================
class ConfigTests final : public juce::UnitTest
{
public:
    ConfigTests() : juce::UnitTest ("Config & Settings", "Session") {}

    void runTest() override
    {
        EngineConfig good;
        good.deviceType = "CoreAudio";
        good.inputDevice = "Qu-32";
        good.outputDevice = "Qu-32";

        beginTest ("validation");
        {
            expect (good.validate().wasOk());
            auto c = good; c.deviceType = "";                           expect (c.validate().failed());
            c = good; c.inputDevice = ""; c.outputDevice = "";          expect (c.validate().failed());
            c = good; c.bufferSize = 100;                               expect (c.validate().failed());
            c = good; c.sampleRate = 0;                                 expect (c.validate().failed());
            for (int size : { 32, 64, 128, 256 })
            {
                c = good; c.bufferSize = size;
                expect (c.validate().wasOk());
            }
        }

        beginTest ("engine config JSON round trip");
        {
            auto c = good;
            c.bufferSize = 128;
            c.autoReconnectSameDevice = false;
            c.startMuted = false;
            juce::String err;
            auto parsed = EngineConfig::fromVar (juce::JSON::parse (juce::JSON::toString (c.toVar())), err);
            expect (parsed.has_value(), err);
            expect (*parsed == c);
            expect (! EngineConfig::fromVar (juce::JSON::parse (R"({"deviceType":"x"})"), err).has_value());
        }

        beginTest ("settings file save/load, corrupted and wrong-version files rejected");
        {
            auto dir = juce::File::createTempFile ("liverig_test");
            dir.createDirectory();
            SettingsStore store (dir.getChildFile ("sub").getChildFile ("settings.json"));

            AppSettings s;
            s.engine = good;
            s.routing.setSource (5, 2);
            expect (store.save (s).wasOk());

            juce::String err;
            auto loaded = store.load (err);
            expect (loaded.has_value(), err);
            expect (loaded->engine == s.engine);
            expect (loaded->routing == s.routing);

            store.getFile().replaceWithText ("{ not json");
            expect (! store.load (err).has_value());
            store.getFile().replaceWithText (R"({"schemaVersion": 99})");
            expect (! store.load (err).has_value());
            expect (err.contains ("schemaVersion"));

            SettingsStore missing (dir.getChildFile ("nope.json"));
            expect (! missing.load (err).has_value());

            dir.deleteRecursively();
        }
    }
};

//==============================================================================
class DeviceDiscoveryTests final : public juce::UnitTest
{
public:
    DeviceDiscoveryTests() : juce::UnitTest ("DeviceDiscovery", "Engine") {}

    void runTest() override
    {
        beginTest ("Qu-32 name matching");
        for (auto* yes : { "Qu-32", "QU-32", "Qu 32", "qu32", "Qu-32 Audio", "Allen & Heath Qu-32", "Qu_32 USB" })
            expect (discovery::isLikelyQu32 (yes), yes);

        for (auto* no : { "Qu-16", "Qu-24", "Qu-SB", "Qu-Pac", "Qu-320", "MacBook Pro Speakers", "", "SQ-5" })
            expect (! discovery::isLikelyQu32 (no), no);

        beginTest ("Allen & Heath Qu driver matching (Windows ASIO names)");
        for (auto* yes : { "Qu-32", "Allen & Heath Qu USB ASIO", "Allen&Heath Qu ASIO Driver", "Qu ASIO", "Qu-16" })
            expect (discovery::isLikelyAllenHeathQu (yes), yes);
        for (auto* no : { "Realtek ASIO", "ASIO4ALL v2", "Focusrite USB ASIO", "Speakers (Realtek(R) Audio)", "" })
            expect (! discovery::isLikelyAllenHeathQu (no), no);

        beginTest ("preferred device type per platform");
        expectEquals (discovery::preferredDeviceType ({ "Windows Audio", "ASIO" }), juce::String ("ASIO"));
        expectEquals (discovery::preferredDeviceType ({ "CoreAudio" }), juce::String ("CoreAudio"));
        expectEquals (discovery::preferredDeviceType ({ "ALSA", "JACK" }), juce::String ("ALSA"));
        expectEquals (discovery::preferredDeviceType ({}), juce::String());
    }
};

static ChannelMapTests channelMapTests;
static RtExchangeTests rtExchangeTests;
static MeterTests meterTests;
static PerformanceMonitorTests performanceMonitorTests;
static PassthroughProcessorTests passthroughProcessorTests;
static ConfigTests configTests;
static DeviceDiscoveryTests deviceDiscoveryTests;
