#include "TakeStreamer.h"

#include <chrono>

namespace liverig
{

TakeStreamer::TakeStreamer()
{
    filler = std::thread ([this] { fillLoop(); });
}

TakeStreamer::~TakeStreamer()
{
    stop();
    quit = true;
    filler.join();
}

juce::Result TakeStreamer::load (const TakeInfo& take, int maxBlockSize, double bufferSeconds)
{
    stop();
    std::lock_guard<std::mutex> lock (fillLock);

    tracks.clear();
    outputPointers.fill (nullptr);
    loaded = false;
    lengthSamples = 0;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    const auto json = juce::JSON::parse (take.folder.getChildFile ("take.json").loadFileAsString());
    const auto* meta = json.getProperty ("tracks", juce::var()).getArray();
    if (meta == nullptr)
        return juce::Result::fail ("take.json has no tracks");

    maxBlock = juce::jmax (64, maxBlockSize);
    sampleRate = take.sampleRate > 0.0 ? take.sampleRate : 48000.0;
    const int ringSize = juce::jmax (maxBlock * 4, (int) (bufferSeconds * sampleRate));

    for (const auto& m : *meta)
    {
        const int channel = (int) m.getProperty ("channel", -1);
        const auto file = take.folder.getChildFile (m.getProperty ("file", "").toString());
        if (channel < 0 || channel >= kMaxChannels || ! file.existsAsFile())
            continue;

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr)
            return juce::Result::fail ("Cannot read " + file.getFileName());

        Track t;
        t.output = channel; // recorded from input n -> played to output n
        lengthSamples = std::max (lengthSamples, reader->lengthInSamples);
        t.reader = std::move (reader);
        t.ring.assign ((size_t) ringSize, 0.0f);
        t.fifo = std::make_unique<juce::AbstractFifo> (ringSize);
        t.block.assign ((size_t) maxBlock, 0.0f);
        tracks.push_back (std::move (t));
    }

    if (tracks.empty())
        return juce::Result::fail ("No playable tracks in this recording");

    readScratch.assign ((size_t) ringSize, 0.0f);
    title = take.title;
    loaded = true;
    resetBuffers (0);
    return juce::Result::ok();
}

void TakeStreamer::unload()
{
    stop();
    std::lock_guard<std::mutex> lock (fillLock);
    tracks.clear();
    outputPointers.fill (nullptr);
    loaded = false;
}

void TakeStreamer::resetBuffers (juce::int64 position)
{
    // caller holds fillLock and the audio thread is not inside pull()
    readPosition = juce::jlimit<juce::int64> (0, lengthSamples, position);
    playedSamples = readPosition;
    for (auto& t : tracks)
        t.fifo->reset();
}

void TakeStreamer::start()
{
    if (! loaded) return;
    if (playedSamples.load() >= lengthSamples)
        seekSeconds (0.0);
    underruns = 0;
    playing = true;
}

void TakeStreamer::stop()
{
    playing = false;
    while (audioInside.load (std::memory_order_acquire) != 0)
        std::this_thread::yield();
}

void TakeStreamer::seekSeconds (double seconds)
{
    stop();
    std::lock_guard<std::mutex> lock (fillLock);
    resetBuffers ((juce::int64) (seconds * sampleRate));
}

double TakeStreamer::getPositionSeconds() const noexcept { return (double) playedSamples.load() / sampleRate; }
double TakeStreamer::getLengthSeconds() const noexcept   { return (double) lengthSamples / sampleRate; }

//==============================================================================
bool TakeStreamer::fillOnce()
{
    if (! loaded || tracks.empty() || readPosition >= lengthSamples)
        return false;

    int space = std::numeric_limits<int>::max();
    for (auto& t : tracks)
        space = std::min (space, t.fifo->getFreeSpace());

    const int chunk = (int) std::min<juce::int64> ({ (juce::int64) space, (juce::int64) 8192, lengthSamples - readPosition });
    if (chunk < 1024 && readPosition + chunk < lengthSamples)
        return false; // wait for more room

    for (auto& t : tracks)
    {
        float* dest[1] = { readScratch.data() };
        t.reader->read (dest, 1, readPosition, chunk);

        int s1, n1, s2, n2;
        t.fifo->prepareToWrite (chunk, s1, n1, s2, n2);
        std::copy_n (readScratch.data(), n1, t.ring.data() + s1);
        std::copy_n (readScratch.data() + n1, n2, t.ring.data() + s2);
        t.fifo->finishedWrite (n1 + n2);
    }

    readPosition += chunk;
    return true;
}

void TakeStreamer::fillLoop()
{
    while (! quit.load())
    {
        bool didWork = false;
        {
            std::lock_guard<std::mutex> lock (fillLock);
            didWork = fillOnce();
        }
        if (! didWork)
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
}

//==============================================================================
const std::array<const float*, kMaxChannels>* TakeStreamer::pull (int numSamples) noexcept
{
    audioInside.fetch_add (1, std::memory_order_acq_rel);

    if (! playing.load (std::memory_order_acquire) || numSamples > maxBlock)
        return nullptr; // caller still calls endBlock()

    for (auto& t : tracks)
        if (t.fifo->getNumReady() < numSamples)
        {
            if (playedSamples.load (std::memory_order_relaxed) >= lengthSamples - numSamples)
                playing.store (false); // end of the recording
            else
                underruns.fetch_add (1, std::memory_order_relaxed);
            return nullptr;
        }

    outputPointers.fill (nullptr);
    for (auto& t : tracks)
    {
        int s1, n1, s2, n2;
        t.fifo->prepareToRead (numSamples, s1, n1, s2, n2);
        std::copy_n (t.ring.data() + s1, n1, t.block.data());
        std::copy_n (t.ring.data() + s2, n2, t.block.data() + n1);
        t.fifo->finishedRead (n1 + n2);
        outputPointers[(size_t) t.output] = t.block.data();
    }

    playedSamples.fetch_add (numSamples, std::memory_order_relaxed);
    return &outputPointers;
}

} // namespace liverig
