// Multitrack recording + take mixing tests.

#include "AllocationTracker.h"

#include "engine/PassthroughProcessor.h"
#include "recording/MultitrackRecorder.h"
#include "recording/TakeMixer.h"

#include <thread>

using namespace liverig;

namespace
{
juce::File tempRoot()
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory)
                 .getNonexistentChildFile ("liverig_rec_test", {}, false);
    f.createDirectory();
    return f;
}

std::unique_ptr<juce::AudioFormatReader> openWav (const juce::File& f)
{
    juce::WavAudioFormat wav;
    return std::unique_ptr<juce::AudioFormatReader> (wav.createReaderFor (f.createInputStream().release(), true));
}
} // namespace

class RecordingTests final : public juce::UnitTest
{
public:
    RecordingTests() : juce::UnitTest ("Multitrack recording", "Engine") {}

    void runTest() override
    {
        beginTest ("records the armed channels from the audio thread into one WAV per channel");
        {
            auto root = tempRoot();
            MultitrackRecorder rec;
            PassthroughProcessor proc;
            proc.setRecorder (&rec);
            proc.setRouting (ChannelMap::identity (4));

            MultitrackRecorder::Setup setup;
            setup.rootFolder = root;
            setup.sampleRate = 48000.0;
            setup.tracks = { { 0, "Alina" }, { 2, "Chitara / acustica" } };
            expect (rec.start (setup).wasOk());
            expect (rec.isRecording());

            // Each channel carries a ramp so ordering errors would show up.
            constexpr int block = 64, blocks = 750; // 1 s
            juce::AudioBuffer<float> in (4, block), out (4, block);
            long heapOps = 0;

            std::thread audio ([&]
            {
                for (int b = 0; b < blocks; ++b)
                {
                    for (int c = 0; c < 4; ++c)
                        for (int i = 0; i < block; ++i)
                            in.setSample (c, i, (float) (c + 1) * 0.1f * (float) ((b * block + i) % 1000) / 1000.0f);

                    test::ScopedAllocationCounter counter;
                    proc.process (in.getArrayOfReadPointers(), 4, out.getArrayOfWritePointers(), 4, block);
                    heapOps += counter.count();
                }
            });
            audio.join();

            expectEquals (heapOps, 0L, "no heap operations on the audio thread while recording");
            expectWithinAbsoluteError (rec.getRecordedSeconds(), 1.0, 1e-9);
            const auto folder = rec.getCurrentTakeFolder();
            rec.stop();
            expect (! rec.isRecording());
            expectEquals ((int) rec.getDroppedBlocks(), 0);

            auto take = TakeInfo::load (folder);
            expect (take.has_value(), "take.json written");
            expectEquals (take->trackFiles.size(), 2);
            expectEquals (take->trackNames[1], juce::String ("Chitara / acustica"));
            expectWithinAbsoluteError (take->durationSeconds, 1.0, 1e-9);

            auto r = openWav (take->trackFiles[1]); // channel 3
            expect (r != nullptr);
            expectEquals ((int) r->numChannels, 1);
            expectEquals ((int) r->bitsPerSample, 24);
            expectEquals ((juce::int64) r->lengthInSamples, (juce::int64) block * blocks);
            juce::AudioBuffer<float> check (1, 2000);
            r->read (&check, 0, 2000, 0, true, false);
            float maxErr = 0.0f;
            for (int i = 0; i < 2000; ++i)
                maxErr = std::max (maxErr, std::abs (check.getSample (0, i) - 3 * 0.1f * (float) (i % 1000) / 1000.0f));
            expect (maxErr < 1.0e-6f, "samples identical within 24-bit precision: " + juce::String (maxErr));

            expectEquals (TakeInfo::scan (root).size(), 1);
            root.deleteRecursively();
        }

        beginTest ("processed tap records after the plugin chain; dry tap ignores it");
        {
            auto root = tempRoot();
            MultitrackRecorder rec;
            MultitrackRecorder::Setup setup;
            setup.rootFolder = root;
            setup.tap = MultitrackRecorder::Tap::processed;
            setup.tracks = { { 0, "Voce" } };
            expect (rec.start (setup).wasOk());

            float dry[16], wet[16];
            std::fill (std::begin (dry), std::end (dry), 0.5f);
            std::fill (std::begin (wet), std::end (wet), 0.25f);
            const float* d[1] = { dry };
            const float* w[1] = { wet };
            rec.capture (MultitrackRecorder::Tap::dry, d, 1, 16);       // ignored
            rec.capture (MultitrackRecorder::Tap::processed, w, 1, 16); // recorded
            const auto folder = rec.getCurrentTakeFolder();
            rec.stop();

            auto take = TakeInfo::load (folder);
            auto r = openWav (take->trackFiles[0]);
            expectEquals ((int) r->lengthInSamples, 16);
            juce::AudioBuffer<float> b (1, 16);
            r->read (&b, 0, 16, 0, true, false);
            expectWithinAbsoluteError (b.getSample (0, 5), 0.25f, 1e-6f);
            root.deleteRecursively();
        }

        beginTest ("refuses to start without armed channels or sample rate; start twice fails");
        {
            auto root = tempRoot();
            MultitrackRecorder rec;
            MultitrackRecorder::Setup s;
            s.rootFolder = root;
            expect (rec.start (s).failed());
            s.tracks = { { 0, "x" } };
            s.sampleRate = 0.0;
            expect (rec.start (s).failed());
            s.sampleRate = 48000.0;
            expect (rec.start (s).wasOk());
            expect (rec.start (s).failed());
            rec.stop();
            root.deleteRecursively();
        }

        beginTest ("full FIFO drops and counts blocks instead of blocking the audio thread");
        {
            auto root = tempRoot();
            MultitrackRecorder rec;
            MultitrackRecorder::Setup s;
            s.rootFolder = root;
            s.tracks = { { 0, "x" } };
            s.fifoSeconds = 0.0; // minimum FIFO (8192 samples)
            expect (rec.start (s).wasOk());
            std::vector<float> big (16384, 0.1f);
            const float* p[1] = { big.data() };
            rec.capture (MultitrackRecorder::Tap::dry, p, 1, 16384); // bigger than the FIFO
            expect (rec.getDroppedBlocks() >= 1);
            rec.stop();
            root.deleteRecursively();
        }

        beginTest ("stop while the audio thread is capturing is safe (stress)");
        {
            auto root = tempRoot();
            MultitrackRecorder rec;
            std::atomic<bool> run { true };
            std::vector<float> data (64, 0.1f);
            std::thread audio ([&]
            {
                const float* p[2] = { data.data(), data.data() };
                while (run) rec.capture (MultitrackRecorder::Tap::dry, p, 2, 64);
            });

            for (int i = 0; i < 25; ++i)
            {
                MultitrackRecorder::Setup s;
                s.rootFolder = root;
                s.tracks = { { 0, "a" }, { 1, "b" } };
                expect (rec.start (s).wasOk());
                std::this_thread::sleep_for (std::chrono::milliseconds (2));
                rec.stop();
            }
            run = false;
            audio.join();
            expectEquals (TakeInfo::scan (root).size(), 25);
            root.deleteRecursively();
        }

        beginTest ("virtual soundcheck: recorded tracks play back to their own outputs, replacing the live mix");
        {
            auto root = tempRoot();
            MultitrackRecorder rec;
            MultitrackRecorder::Setup s;
            s.rootFolder = root;
            s.tracks = { { 1, "Emi" }, { 3, "Pian" } };
            expect (rec.start (s).wasOk());
            constexpr int total = 48000;
            std::vector<float> a (total), b (total);
            for (int i = 0; i < total; ++i) { a[(size_t) i] = 0.5f * (float) (i % 480) / 480.0f; b[(size_t) i] = -0.25f; }
            const float* p[4] = { nullptr, a.data(), nullptr, b.data() };
            rec.capture (MultitrackRecorder::Tap::dry, p, 4, total);
            const auto folder = rec.getCurrentTakeFolder();
            rec.stop();

            TakeStreamer streamer;
            expect (streamer.load (*TakeInfo::load (folder), 256).wasOk());
            expectWithinAbsoluteError (streamer.getLengthSeconds(), 1.0, 1e-9);

            PassthroughProcessor proc;
            proc.setPlayback (&streamer);
            proc.setRouting (ChannelMap::identity (4));
            proc.setOutputMuted (false);

            constexpr int block = 64;
            juce::AudioBuffer<float> in (4, block), out (4, block);
            for (int c = 0; c < 4; ++c) juce::FloatVectorOperations::fill (in.getWritePointer (c), 0.9f, block); // live signal
            auto run = [&] { proc.process (in.getArrayOfReadPointers(), 4, out.getArrayOfWritePointers(), 4, block); };

            run();
            expectEquals (out.getSample (1, 0), 0.9f, "not playing: live routing");

            streamer.start();
            for (int i = 0; i < 400 && streamer.getPositionSeconds() == 0.0; ++i)
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (2));
                run(); // early blocks may underrun until the reader has filled the buffer
            }

            long heapOps = 0, checked = 0;
            float maxErr = 0.0f;
            for (int blk = 0; blk < 300; ++blk)
            {
                const auto posBefore = (juce::int64) std::llround (streamer.getPositionSeconds() * 48000.0);
                test::ScopedAllocationCounter counter;
                run();
                heapOps += counter.count();
                const auto posAfter = (juce::int64) std::llround (streamer.getPositionSeconds() * 48000.0);
                if (posAfter == posBefore + block)
                {
                    for (int i = 0; i < block; ++i)
                        maxErr = std::max (maxErr, std::abs (out.getSample (1, i) - a[(size_t) (posBefore + i)]));
                    expectEquals (out.getSample (3, 0), -0.25f);
                    expectEquals (out.getSample (0, 0), 0.9f, "outputs without a track keep the live signal");
                    ++checked;
                }
                else
                {
                    std::this_thread::sleep_for (std::chrono::milliseconds (1)); // let the reader catch up
                }
            }
            expect (checked > 100, "blocks played: " + juce::String (checked));
            expect (maxErr < 1.0e-6f, "track samples exact (24-bit): " + juce::String (maxErr));
            expectEquals (heapOps, 0L, "no heap operations on the audio thread during playback");

            proc.setOutputMuted (true);
            run();
            expectEquals (out.getSample (1, 0), 0.0f, "mute silences playback too");

            streamer.seekSeconds (0.5);
            expect (! streamer.isPlaying());
            expectWithinAbsoluteError (streamer.getPositionSeconds(), 0.5, 1e-9);
            streamer.unload();
            root.deleteRecursively();
        }

        beginTest ("mix math: fader, constant-power pan, mute/solo");
        {
            expectEquals (takemix::faderGain (-60.0f), 0.0f);
            expectWithinAbsoluteError (takemix::faderGain (-6.0f), 0.501187f, 1e-5f);
            float l, r;
            takemix::panGains (0.0f, l, r);
            expectWithinAbsoluteError (l, 0.7071068f, 1e-6f);
            expectWithinAbsoluteError (r, 0.7071068f, 1e-6f);
            takemix::panGains (-1.0f, l, r);
            expectWithinAbsoluteError (l, 1.0f, 1e-6f);
            expectWithinAbsoluteError (r, 0.0f, 1e-6f);

            std::vector<TrackMix> mix (3);
            expect (takemix::audible (mix, 1));
            mix[2].solo = true;
            expect (! takemix::audible (mix, 1) && takemix::audible (mix, 2));
            mix[2].mute = true;
            expect (! takemix::audible (mix, 2));

            auto back = TrackMix::fromVar (juce::JSON::parse (juce::JSON::toString (TrackMix::toVar (mix))), 3);
            expect (back[2].solo && back[2].mute && ! back[0].solo);
        }

        beginTest ("export mix: stereo WAV with the fader settings applied");
        {
            auto root = tempRoot();
            MultitrackRecorder rec;
            MultitrackRecorder::Setup s;
            s.rootFolder = root;
            s.tracks = { { 0, "Voce" }, { 1, "Pian" } };
            expect (rec.start (s).wasOk());
            std::vector<float> a (4800, 0.2f), b (4800, 0.4f);
            const float* p[2] = { a.data(), b.data() };
            rec.capture (MultitrackRecorder::Tap::dry, p, 2, 4800);
            const auto folder = rec.getCurrentTakeFolder();
            rec.stop();

            auto take = TakeInfo::load (folder);
            std::vector<TrackMix> mix (2);
            mix[0].pan = -1.0f;            // voice hard left, unity
            mix[1].gainDb = -6.0f;         // piano centre, -6 dB
            expect (take->saveMix (TrackMix::toVar (mix)).wasOk());
            expect (TakeInfo::load (folder)->mix.isArray(), "mix settings saved in take.json");

            const auto out = folder.getChildFile ("Mix.wav");
            double lastProgress = 0.0;
            expect (takemix::renderToFile (*take, mix, out, [&] (double p) { lastProgress = p; return true; }).wasOk());
            expectWithinAbsoluteError (lastProgress, 1.0, 1e-9);

            auto r = openWav (out);
            expectEquals ((int) r->numChannels, 2);
            expectEquals ((int) r->lengthInSamples, 4800);
            juce::AudioBuffer<float> buf (2, 10);
            r->read (&buf, 0, 10, 100, true, true);
            const float piano = 0.4f * takemix::faderGain (-6.0f) * 0.7071068f;
            expectWithinAbsoluteError (buf.getSample (0, 0), 0.2f + piano, 1e-5f);
            expectWithinAbsoluteError (buf.getSample (1, 0), piano, 1e-5f);
            root.deleteRecursively();
        }
    }
};

static RecordingTests recordingTests;
