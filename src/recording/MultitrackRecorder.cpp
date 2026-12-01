#include "MultitrackRecorder.h"

#include <juce_events/juce_events.h>

#include <thread>

namespace liverig
{

struct MultitrackRecorder::Session
{
    Setup setup;
    juce::File folder;
    juce::Time startTime;
    // index = input channel; nullptr = not armed. Fixed size: no lookup cost on the audio thread.
    std::array<std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>, kMaxChannels> writers;
};

MultitrackRecorder::MultitrackRecorder()
{
    writerThread.startThread (juce::Thread::Priority::normal);
}

MultitrackRecorder::~MultitrackRecorder()
{
    stop();
    writerThread.stopThread (4000);
}

juce::File MultitrackRecorder::defaultRootFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("LiveRig Recordings");
}

static juce::String safeFileName (const juce::String& s)
{
    auto r = juce::File::createLegalFileName (s.trim());
    return r.isEmpty() ? juce::String ("Track") : r;
}

juce::Result MultitrackRecorder::start (const Setup& setup)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (isRecording())
        return juce::Result::fail ("Already recording");
    if (setup.tracks.empty())
        return juce::Result::fail ("No channels armed for recording");
    if (! (setup.sampleRate > 0.0))
        return juce::Result::fail ("No sample rate (open the audio device first)");

    if (auto r = setup.rootFolder.createDirectory(); r.failed())
        return juce::Result::fail ("Cannot create " + setup.rootFolder.getFullPathName() + ": " + r.getErrorMessage());

    // Rough disk check: tracks * rate * 3 bytes * 1 hour must fit.
    const auto bytesPerHour = (juce::int64) setup.tracks.size() * (juce::int64) setup.sampleRate * (setup.bitDepth / 8) * 3600;
    const auto freeBytes = setup.rootFolder.getBytesFreeOnVolume();
    if (freeBytes > 0 && freeBytes < bytesPerHour)
        return juce::Result::fail ("Not enough free disk space for one hour of recording ("
                                   + juce::File::descriptionOfSizeInBytes (freeBytes) + " free, need "
                                   + juce::File::descriptionOfSizeInBytes (bytesPerHour) + ")");

    auto session = std::make_unique<Session>();
    session->setup = setup;
    session->startTime = juce::Time::getCurrentTime();
    session->folder = setup.rootFolder.getNonexistentChildFile (session->startTime.formatted ("%Y-%m-%d %H-%M-%S"), {}, false);

    if (auto r = session->folder.createDirectory(); r.failed())
        return juce::Result::fail ("Cannot create take folder: " + r.getErrorMessage());

    juce::WavAudioFormat wav;
    const int fifoSamples = juce::jmax (8192, (int) (setup.fifoSeconds * setup.sampleRate));

    for (const auto& t : setup.tracks)
    {
        if (t.channel < 0 || t.channel >= kMaxChannels || session->writers[(size_t) t.channel] != nullptr)
            continue;

        const auto file = session->folder.getChildFile (juce::String (t.channel + 1).paddedLeft ('0', 2) + " "
                                                        + safeFileName (t.name) + ".wav");
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
            return juce::Result::fail ("Cannot write " + file.getFullPathName());

        auto options = juce::AudioFormatWriterOptions{}.withSampleRate (setup.sampleRate)
                                                       .withNumChannels (1)
                                                       .withBitsPerSample (setup.bitDepth);
        auto writer = wav.createWriterFor (stream, options);
        if (writer == nullptr)
            return juce::Result::fail ("Cannot create WAV writer for " + file.getFileName());

        session->writers[(size_t) t.channel] = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (
            writer.release(), writerThread, fifoSamples);
    }

    samplesRecorded = 0;
    dropped = 0;
    currentFolder = session->folder;
    owned = std::move (session);
    active.store (owned.get(), std::memory_order_release); // audio thread starts writing from the next block
    return juce::Result::ok();
}

void MultitrackRecorder::stop()
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (owned == nullptr)
        return;

    active.store (nullptr, std::memory_order_release);

    // Wait (message thread only) until the audio thread has left capture().
    while (audioInside.load (std::memory_order_acquire) != 0)
        std::this_thread::yield();

    const double seconds = getRecordedSeconds();
    const auto droppedNow = dropped.load();

    // Destroying the ThreadedWriters flushes what's left and closes the files.
    for (auto& w : owned->writers)
        w.reset();

    // take.json
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "LiveRig");
    root->setProperty ("sampleRate", owned->setup.sampleRate);
    root->setProperty ("bitDepth", owned->setup.bitDepth);
    root->setProperty ("tap", owned->setup.tap == Tap::dry ? "dry" : "processed");
    root->setProperty ("started", owned->startTime.toISO8601 (true));
    root->setProperty ("durationSeconds", seconds);
    root->setProperty ("droppedBlocks", (juce::int64) droppedNow);
    juce::Array<juce::var> tracks;
    for (const auto& t : owned->setup.tracks)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("channel", t.channel);
        o->setProperty ("name", t.name);
        o->setProperty ("file", juce::String (t.channel + 1).paddedLeft ('0', 2) + " " + safeFileName (t.name) + ".wav");
        tracks.add (juce::var (o));
    }
    root->setProperty ("tracks", tracks);
    owned->folder.getChildFile ("take.json").replaceWithText (juce::JSON::toString (juce::var (root)));

    owned.reset();
}

double MultitrackRecorder::getRecordedSeconds() const noexcept
{
    const double sr = owned != nullptr ? owned->setup.sampleRate : 48000.0;
    return (double) samplesRecorded.load() / sr;
}

MultitrackRecorder::Tap MultitrackRecorder::getTap() const noexcept
{
    return owned != nullptr ? owned->setup.tap : Tap::dry;
}

int MultitrackRecorder::getNumTracks() const noexcept
{
    int n = 0;
    if (owned != nullptr)
        for (auto& w : owned->writers)
            if (w != nullptr) ++n;
    return n;
}

void MultitrackRecorder::capture (Tap tap, const float* const* channelData, int numChannels, int numSamples) noexcept
{
    if (active.load (std::memory_order_relaxed) == nullptr || numSamples <= 0)
        return;

    audioInside.fetch_add (1, std::memory_order_acq_rel);
    Session* s = active.load (std::memory_order_acquire); // re-check after announcing ourselves

    if (s != nullptr && s->setup.tap == tap)
    {
        bool anyDropped = false;
        numChannels = juce::jmin (numChannels, kMaxChannels);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* w = s->writers[(size_t) ch].get();
            if (w == nullptr || channelData[ch] == nullptr)
                continue;

            const float* one[1] = { channelData[ch] };
            anyDropped |= ! w->write (one, numSamples);
        }

        if (anyDropped)
            dropped.fetch_add (1, std::memory_order_relaxed);
        samplesRecorded.fetch_add ((std::uint64_t) numSamples, std::memory_order_relaxed);
    }

    audioInside.fetch_sub (1, std::memory_order_acq_rel);
}

//==============================================================================
std::optional<TakeInfo> TakeInfo::load (const juce::File& folder)
{
    const auto json = juce::JSON::parse (folder.getChildFile ("take.json").loadFileAsString());
    if (! json.isObject())
        return std::nullopt;

    TakeInfo t;
    t.folder = folder;
    t.title = folder.getFileName();
    t.sampleRate = (double) json.getProperty ("sampleRate", 0.0);
    t.durationSeconds = (double) json.getProperty ("durationSeconds", 0.0);
    t.droppedBlocks = (std::uint64_t) (juce::int64) json.getProperty ("droppedBlocks", 0);
    t.mix = json.getProperty ("mix", juce::var());

    if (const auto* tracks = json.getProperty ("tracks", juce::var()).getArray())
        for (const auto& tr : *tracks)
        {
            const auto f = folder.getChildFile (tr.getProperty ("file", "").toString());
            if (f.existsAsFile())
            {
                t.trackNames.add (tr.getProperty ("name", f.getFileNameWithoutExtension()).toString());
                t.trackFiles.add (f);
            }
        }

    return t;
}

juce::Array<TakeInfo> TakeInfo::scan (const juce::File& rootFolder)
{
    juce::Array<TakeInfo> takes;
    for (const auto& entry : juce::RangedDirectoryIterator (rootFolder, false, "*", juce::File::findDirectories))
        if (auto t = load (entry.getFile()))
            takes.add (*t);

    std::sort (takes.begin(), takes.end(), [] (const TakeInfo& a, const TakeInfo& b) { return a.title > b.title; });
    return takes;
}

juce::Result TakeInfo::saveMix (const juce::var& mixSettings) const
{
    const auto file = folder.getChildFile ("take.json");
    auto json = juce::JSON::parse (file.loadFileAsString());
    if (! json.isObject())
        return juce::Result::fail ("take.json missing");
    json.getDynamicObject()->setProperty ("mix", mixSettings);
    return file.replaceWithText (juce::JSON::toString (json)) ? juce::Result::ok()
                                                             : juce::Result::fail ("Cannot write take.json");
}

} // namespace liverig
