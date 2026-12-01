// Integration tests: the real AudioDeviceManager + AudioEngine driven by the
// test-only VirtualDeviceType (see VirtualAudioDevice.h). These verify engine
// behaviour, not hardware: QU-32 / Core Audio validation is separate and
// manual (see docs/HARDWARE_VALIDATION.md).

#include "VirtualAudioDevice.h"

#include "engine/AudioEngine.h"

#include <chrono>
#include <thread>

using namespace liverig;
using namespace liverig::test;

namespace
{
const juce::String kQu = "Qu-32 (virtual)";
const juce::String kOther = "Built-in Output (virtual)";

template <typename Pred>
bool waitFor (Pred pred, int timeoutMs = 2000)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (pred()) return true;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    return pred();
}

struct Rig
{
    /** preselectType = true mirrors the real app on macOS, where JUCE has
        already selected "CoreAudio" (without opening a device) at startup. */
    explicit Rig (bool preselectType = true)
    {
        auto t = std::make_unique<VirtualDeviceType>();
        type = t.get();
        // "Other" plugged first so it is the system default JUCE falls back to.
        type->plug ({ kOther, 2, 2 }); // has inputs, so an unguarded fallback would pass audio
        type->plug ({ kQu });
        dm.addAudioDeviceType (std::move (t)); // only device type -> no platform types created

        if (preselectType)
        {
            dm.setCurrentAudioDeviceType ("Virtual", false); // JUCE opens its default device here...
            dm.closeAudioDevice();                           // ...which we close before the engine exists
        }

        engine = std::make_unique<AudioEngine> (dm);
        engine->setReconnectIntervalMs (0);
    }

    ~Rig() { engine.reset(); }

    EngineConfig config (int bufferSize = 64, double rate = 48000.0) const
    {
        EngineConfig c;
        c.deviceType = "Virtual";
        c.inputDevice = kQu;
        c.outputDevice = kQu;
        c.sampleRate = rate;
        c.bufferSize = bufferSize;
        c.startMuted = false;
        return c;
    }

    std::shared_ptr<DeviceObservations> qu() { return type->observations (kQu); }
    std::shared_ptr<DeviceObservations> other() { return type->observations (kOther); }

    /** Waits until the device has delivered `blocks` more callbacks. */
    bool waitBlocks (DeviceObservations& obs, int blocks)
    {
        const auto target = obs.callbacks.load() + (std::uint64_t) blocks;
        return waitFor ([&] { return obs.callbacks.load() >= target; });
    }

    juce::AudioDeviceManager dm;
    VirtualDeviceType* type = nullptr;
    std::unique_ptr<AudioEngine> engine;
};

} // namespace

class AudioEngineIntegrationTests final : public juce::UnitTest
{
public:
    AudioEngineIntegrationTests() : juce::UnitTest ("AudioEngine integration (virtual device)", "Integration") {}

    void runTest() override
    {
        beginTest ("device enumeration");
        {
            Rig rig;
            expect (rig.engine->getDeviceTypeNames().contains ("Virtual"));
            auto names = rig.engine->getDeviceNames ("Virtual", true);
            expect (names.contains (kQu) && names.contains (kOther));

            juce::String err;
            auto caps = rig.engine->queryCapabilities (rig.config(), err);
            expect (caps.has_value(), err);
            expectEquals (caps->numInputs(), 32);
            expectEquals (caps->numOutputs(), 32);
            expect (caps->supportsBufferSize (32) && caps->supportsBufferSize (256));
        }

        for (int bufferSize : { 32, 64, 128, 256 })
        {
            beginTest ("48 kHz / " + juce::String (bufferSize) + " samples: open, 32x32 passthrough, meters, stats");
            Rig rig;
            rig.engine->setRouting (ChannelMap::identity (32));
            auto r = rig.engine->open (rig.config (bufferSize));
            expect (r.wasOk(), r.getErrorMessage());

            auto st = rig.engine->getStatus();
            expect (st.state == EngineState::Running);
            expectEquals (st.actualSampleRate, 48000.0);
            expectEquals (st.actualBufferSize, bufferSize);
            expectEquals (st.numInputs, 32);
            expectEquals (st.numOutputs, 32);
            expectEquals (st.reportedInputLatency, 10 + bufferSize);
            expectEquals (st.reportedOutputLatency, 12 + bufferSize);
            expect (st.qu32Detected);
            expect (! st.outputMuted);

            auto& obs = *rig.qu();
            obs.reset();
            expect (rig.waitBlocks (obs, 50), "device kept streaming");

            bool exact = true;
            for (int ch = 0; ch < 32; ++ch)
                exact &= obs.lastOutput[(size_t) ch].load() == inputDcValue (ch);
            expect (exact, "every output carries its own input");
            expect (! obs.inconsistentBlock.load(), "every sample of every block written");
            expectEquals (obs.allocationsInCallback.load(), 0L, "no heap operations in the audio callback");

            auto in = rig.engine->getProcessor().getInputMeters().consume (31);
            expectWithinAbsoluteError (in.peak, inputDcValue (31), 1e-7f);
            auto out = rig.engine->getProcessor().getOutputMeters().consume (0);
            expectWithinAbsoluteError (out.peak, inputDcValue (0), 1e-7f);

            rig.engine->poll();
            st = rig.engine->getStatus();
            expect (st.perf.callbacks >= 50);
            expect (st.perf.loadAverage >= 0.0f && st.perf.loadAverage < 1.0f);
            expectEquals ((int) st.unauthorisedBlocks, 0);
            logMessage ("  callbacks " + juce::String ((juce::int64) st.perf.callbacks)
                        + ", engine DSP load avg " + juce::String (st.perf.loadAverage * 100.0f, 3) + "%"
                        + " (virtual device on CI VM; not a Mac measurement)");

            rig.engine->close();
            expect (rig.engine->getStatus().state == EngineState::Stopped);
            expect (rig.dm.getCurrentAudioDevice() == nullptr);
        }

        beginTest ("live routing change and mute while streaming");
        {
            Rig rig;
            rig.engine->setRouting (ChannelMap::identity (32));
            expect (rig.engine->open (rig.config()).wasOk());
            auto& obs = *rig.qu();

            ChannelMap m;
            m.setSource (0, 7);
            m.setSource (1, 7);
            rig.engine->setRouting (m);
            rig.waitBlocks (obs, 5);
            expectEquals (obs.lastOutput[0].load(), inputDcValue (7));
            expectEquals (obs.lastOutput[1].load(), inputDcValue (7));
            expectEquals (obs.lastOutput[2].load(), 0.0f, "unrouted output silent");

            rig.engine->setOutputMuted (true);
            rig.waitBlocks (obs, 5);
            expectEquals (obs.lastOutput[0].load(), 0.0f, "muted");
            rig.engine->setOutputMuted (false);
            rig.waitBlocks (obs, 5);
            expectEquals (obs.lastOutput[0].load(), inputDcValue (7), "unmuted");

            rig.engine->poll(); // garbage-collect retired routing snapshots
            expectEquals (obs.allocationsInCallback.load(), 0L);
        }

        beginTest ("startMuted: explicit open starts with outputs muted");
        {
            Rig rig;
            rig.engine->setRouting (ChannelMap::identity (32));
            auto c = rig.config();
            c.startMuted = true;
            expect (rig.engine->open (c).wasOk());
            auto& obs = *rig.qu();
            obs.reset();
            rig.waitBlocks (obs, 10);
            expect (rig.engine->getStatus().outputMuted);
            expectEquals ((int) obs.nonZeroOutputBlocks.load(), 0);
        }

        beginTest ("unsupported buffer size / sample rate rejected without fallback; running device untouched");
        {
            Rig rig;
            expect (rig.engine->open (rig.config (64)).wasOk());

            auto bad = rig.config (1024); // valid project size, not offered by device
            auto r = rig.engine->open (bad);
            expect (r.failed());
            expect (r.getErrorMessage().contains ("1024"), r.getErrorMessage());

            r = rig.engine->open (rig.config (64, 96000.0));
            expect (r.failed());
            expect (r.getErrorMessage().contains ("96000"), r.getErrorMessage());

            auto st = rig.engine->getStatus();
            expect (st.state == EngineState::Running, "previous device still running");
            expectEquals (st.actualBufferSize, 64);
        }

        beginTest ("missing device and unknown type fail with Error state");
        {
            Rig rig;
            auto c = rig.config();
            c.inputDevice = c.outputDevice = "Not Here";
            expect (rig.engine->open (c).failed());
            expect (rig.engine->getStatus().state == EngineState::Error);
            expect (rig.dm.getCurrentAudioDevice() == nullptr);

            c = rig.config();
            c.deviceType = "ASIO";
            expect (rig.engine->open (c).failed());
        }

        beginTest ("device lost: no silent switch to another device; system fallback device kept silent and closed");
        {
            Rig rig;
            rig.engine->setRouting (ChannelMap::identity (32));
            auto c = rig.config();
            c.autoReconnectSameDevice = false;
            expect (rig.engine->open (c).wasOk());
            auto& other = *rig.other();
            other.reset();

            rig.type->unplug (kQu); // JUCE's manager reacts by opening its default device

            auto* fallback = rig.dm.getCurrentAudioDevice();
            logMessage (juce::String ("  JUCE opened after unplug: ")
                        + (fallback != nullptr ? fallback->getName() : juce::String ("<nothing>")));

            if (fallback != nullptr)
            {
                rig.waitBlocks (other, 10);
                expectEquals ((int) other.nonZeroOutputBlocks.load(), 0, "fallback device received only silence");
            }

            rig.engine->poll();
            auto st = rig.engine->getStatus();
            expect (st.state == EngineState::DeviceLost);
            expect (st.lastError.contains ("will not switch"), st.lastError);
            expect (rig.dm.getCurrentAudioDevice() == nullptr, "fallback device closed");

            // Re-plugging does nothing when auto-reconnect is off.
            rig.type->plug ({ kQu });
            rig.engine->poll();
            expect (rig.engine->getStatus().state == EngineState::DeviceLost);
            expect (rig.dm.getCurrentAudioDevice() == nullptr);
        }

        beginTest ("auto-reconnect reopens only the SAME device, keeping operator's mute choice");
        {
            Rig rig;
            rig.engine->setRouting (ChannelMap::identity (32));
            expect (rig.engine->open (rig.config (128)).wasOk()); // startMuted=false, operator unmuted
            rig.type->unplug (kQu);
            rig.engine->poll();
            expect (rig.engine->getStatus().state == EngineState::DeviceLost);

            // While the device is absent, polling never opens anything.
            for (int i = 0; i < 5; ++i) rig.engine->poll();
            expect (rig.dm.getCurrentAudioDevice() == nullptr);

            rig.type->plug ({ kQu });
            rig.engine->poll();
            rig.engine->poll(); // (closes anything the manager opened, then reconnects)

            auto st = rig.engine->getStatus();
            expect (st.state == EngineState::Running, st.lastError);
            expectEquals (st.runningDeviceName, kQu);
            expectEquals (st.actualBufferSize, 128, "same settings");
            expectEquals (st.reconnectCount, 1);
            expect (! st.outputMuted, "mute state preserved across reconnect");

            auto& obs = *rig.qu();
            obs.reset();
            rig.waitBlocks (obs, 10);
            expectEquals (obs.lastOutput[3].load(), inputDcValue (3), "audio flows again");
        }

        beginTest ("device-type switch: JUCE's transient default device is kept silent");
        {
            Rig rig (false); // no type selected yet -> open() must switch type
            rig.engine->setRouting (ChannelMap::identity (32));
            auto& other = *rig.other();
            other.reset();

            expect (rig.engine->open (rig.config()).wasOk());
            auto st = rig.engine->getStatus();
            expectEquals (st.runningDeviceName, kQu);
            expectEquals ((int) other.nonZeroOutputBlocks.load(), 0, "transient default device got only silence");
            logMessage ("  transient default-device blocks silenced: " + juce::String ((juce::int64) st.unauthorisedBlocks)
                        + " (callbacks seen by that device: " + juce::String ((juce::int64) other.callbacks.load()) + ")");

            auto& qu = *rig.qu();
            qu.reset();
            rig.waitBlocks (qu, 5);
            expectEquals (qu.lastOutput[0].load(), inputDcValue (0));
        }

        beginTest ("engine destruction while streaming is clean");
        {
            Rig rig;
            expect (rig.engine->open (rig.config (32)).wasOk());
            rig.waitBlocks (*rig.qu(), 10);
            rig.engine.reset();
            expect (rig.dm.getCurrentAudioDevice() == nullptr);
        }
    }
};

static AudioEngineIntegrationTests audioEngineIntegrationTests;
