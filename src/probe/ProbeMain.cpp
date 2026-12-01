// liverig-probe: headless device inspection and passthrough runner.
//
//   liverig-probe list
//       List device types and devices with channel counts, sample rates and
//       buffer sizes. Flags devices that look like a Qu-32.
//
//   liverig-probe run --device "Qu-32" [--in NAME] [--out NAME] [--type CoreAudio|ASIO|"Windows Audio"]
//                     [--rate 48000] [--buffer 64] [--seconds 30]
//                     [--route none|split|identity] [--unmute] [--no-reconnect]
//       Opens the device with the exact settings via the real AudioEngine and
//       prints one status line per second (state, DSP load, xruns, levels).
//       Outputs stay MUTED unless --unmute is given. Default routing is none
//       (input metering only). "split" = inputs 1-16 -> outputs 17-32 (the
//       QU-32-safe layout). "identity" can create a USB feedback loop on a QU-32.
//
// Exit code is non-zero if the device could not be opened or was lost.

#include "engine/AudioEngine.h"
#include "engine/DeviceDiscovery.h"
#include "engine/MeterMath.h"

#include <juce_events/juce_events.h>

#include <cstdio>

using namespace liverig;

namespace
{

juce::String argValue (const juce::StringArray& args, const juce::String& name, const juce::String& fallback = {})
{
    const int i = args.indexOf (name);
    return (i >= 0 && i + 1 < args.size()) ? args[i + 1] : fallback;
}

void print (const juce::String& s)
{
    std::printf ("%s\n", s.toRawUTF8());
    std::fflush (stdout);
}

int listDevices (juce::AudioDeviceManager& dm)
{
    for (auto* type : dm.getAvailableDeviceTypes())
    {
        type->scanForDevices();
        print ("Device type: " + type->getTypeName()
               + (type->hasSeparateInputsAndOutputs() ? " (separate inputs/outputs)" : ""));

        juce::StringArray names = type->getDeviceNames (false);
        for (auto& n : type->getDeviceNames (true))
            names.addIfNotAlreadyThere (n);

        if (names.isEmpty())
            print ("  (no devices)");

        for (auto& name : names)
        {
            const bool isIn  = type->getDeviceNames (true).contains (name);
            const bool isOut = type->getDeviceNames (false).contains (name);

            juce::String error;
            auto caps = discovery::query (*type, isIn ? name : juce::String(), isOut ? name : juce::String(), error);

            print ("- " + name + (discovery::isLikelyQu32 (name) ? "   <-- looks like a Qu-32"
                                  : discovery::isLikelyAllenHeathQu (name) ? "   <-- looks like an Allen & Heath Qu device/driver" : ""));
            if (caps)
                print ("  " + discovery::describe (*caps).replace ("\n", "\n  "));
            else
                print ("  could not query: " + error);
        }
    }
    return 0;
}

juce::String levelSummary (MeterBank& bank, int numChannels)
{
    float maxPeak = 0.0f;
    int maxCh = -1, clipped = 0;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto r = bank.consume (ch);
        if (r.peak > maxPeak) { maxPeak = r.peak; maxCh = ch; }
        if (r.clipped) ++clipped;
    }

    juce::String s;
    s << juce::String (meter::gainToDb (maxPeak), 1) << " dBFS";
    if (maxCh >= 0) s << " (ch " << (maxCh + 1) << ")";
    if (clipped > 0) s << " clips:" << clipped;
    return s;
}

int runDevice (juce::AudioDeviceManager& dm, const juce::StringArray& args)
{
    AudioEngine engine (dm);

    EngineConfig config;
    const auto device = argValue (args, "--device");
    juce::StringArray typeNames;
    for (auto* t : dm.getAvailableDeviceTypes()) typeNames.add (t->getTypeName());
    config.deviceType   = argValue (args, "--type", discovery::preferredDeviceType (typeNames));
    config.inputDevice  = argValue (args, "--in", device);
    config.outputDevice = argValue (args, "--out", device);
    config.sampleRate   = argValue (args, "--rate", "48000").getDoubleValue();
    config.bufferSize   = argValue (args, "--buffer", "64").getIntValue();
    config.startMuted   = ! args.contains ("--unmute");
    config.autoReconnectSameDevice = ! args.contains ("--no-reconnect");
    const int seconds   = argValue (args, "--seconds", "10").getIntValue();

    const auto route = argValue (args, "--route", "none");
    if (route == "identity")   engine.setRouting (ChannelMap::identity (kMaxChannels));
    else if (route == "split") engine.setRouting (ChannelMap::splitInputsToOutputs (0, 16, 16));
    else                       engine.setRouting (ChannelMap()); // none: outputs silent, meters only
    print ("Routing: " + route);

    if (auto r = engine.open (config); r.failed())
    {
        print ("OPEN FAILED: " + r.getErrorMessage());
        return 2;
    }

    auto st = engine.getStatus();
    print ("Opened '" + st.runningDeviceName + "' " + juce::String (st.actualSampleRate) + " Hz, buffer "
           + juce::String (st.actualBufferSize) + ", " + juce::String (st.numInputs) + " in / "
           + juce::String (st.numOutputs) + " out");
    print ("Reported (not measured) latency: in " + juce::String (st.reportedInputLatency) + " + out "
           + juce::String (st.reportedOutputLatency) + " = " + juce::String (st.reportedRoundTripSamples())
           + " samples (" + juce::String (1000.0 * st.reportedRoundTripSamples() / st.actualSampleRate, 2) + " ms)");
    print (juce::String ("Outputs: ") + (st.outputMuted ? "MUTED (pass --unmute to pass audio)" : "PASSING AUDIO"));
    if (st.qu32Detected) print ("Device name matches Qu-32 pattern.");
    else if (st.allenHeathQuDetected) print ("Device name matches Allen & Heath Qu pattern (model not in name).");

    bool lost = false;

    for (int s = 1; s <= seconds; ++s)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1000);
        engine.poll();
        st = engine.getStatus();

        juce::String line;
        line << "[" << s << "s] " << toString (st.state)
             << " | callbacks " << (juce::int64) st.perf.callbacks
             << " | DSP load avg " << juce::String (st.perf.loadAverage * 100.0f, 2) << "% peak "
             << juce::String (st.perf.loadPeak * 100.0f, 2) << "%"
             << " | max interval " << juce::String (st.perf.maxIntervalMs, 2) << " ms"
             << " | timing anomalies " << (juce::int64) st.perf.timingAnomalies
             << " | xruns dev " << st.deviceXRuns << " total " << st.managerXRuns
             << " | in " << levelSummary (engine.getProcessor().getInputMeters(), st.numInputs)
             << " | out " << levelSummary (engine.getProcessor().getOutputMeters(), st.numOutputs);
        print (line);

        if (st.state != EngineState::Running)
        {
            print ("  " + st.lastError);
            lost = true;
        }
    }

    engine.close();
    return lost ? 3 : 0;
}

} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit; // message manager for device notifications

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    juce::AudioDeviceManager dm;

    if (args.isEmpty() || args[0] == "list")
        return listDevices (dm);

    if (args[0] == "run")
        return runDevice (dm, args);

    print ("usage: liverig-probe list | run --device NAME [--rate 48000] [--buffer 64] [--seconds 10] [--route none|split|identity] [--unmute]");
    return 1;
}
