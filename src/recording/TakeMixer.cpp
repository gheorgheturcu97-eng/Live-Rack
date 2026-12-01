#include "TakeMixer.h"

#include <cmath>

namespace liverig
{

juce::var TrackMix::toVar (const std::vector<TrackMix>& mix)
{
    juce::Array<juce::var> arr;
    for (const auto& m : mix)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("gainDb", m.gainDb);
        o->setProperty ("pan", m.pan);
        o->setProperty ("mute", m.mute);
        o->setProperty ("solo", m.solo);
        arr.add (juce::var (o));
    }
    return arr;
}

std::vector<TrackMix> TrackMix::fromVar (const juce::var& v, size_t numTracks)
{
    std::vector<TrackMix> mix (numTracks);
    if (const auto* arr = v.getArray())
        for (size_t i = 0; i < numTracks && i < (size_t) arr->size(); ++i)
        {
            const auto& o = arr->getReference ((int) i);
            mix[i].gainDb = juce::jlimit (-100.0f, 12.0f, (float) o.getProperty ("gainDb", 0.0f));
            mix[i].pan = juce::jlimit (-1.0f, 1.0f, (float) o.getProperty ("pan", 0.0f));
            mix[i].mute = (bool) o.getProperty ("mute", false);
            mix[i].solo = (bool) o.getProperty ("solo", false);
        }
    return mix;
}

void TrackMixState::set (const TrackMix& m, bool anySolo) noexcept
{
    float l, r;
    takemix::panGains (m.pan, l, r);
    gain.store (takemix::faderGain (m.gainDb));
    panL.store (l);
    panR.store (r);
    audible.store (! m.mute && (! anySolo || m.solo));
}

namespace takemix
{

float faderGain (float gainDb) noexcept
{
    return gainDb <= -60.0f ? 0.0f : std::pow (10.0f, gainDb / 20.0f);
}

void panGains (float pan, float& left, float& right) noexcept
{
    const float theta = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    left = std::cos (theta);
    right = std::sin (theta);
}

bool audible (const std::vector<TrackMix>& mix, size_t index) noexcept
{
    bool anySolo = false;
    for (const auto& m : mix) anySolo |= m.solo;
    const auto& m = mix[index];
    return ! m.mute && (! anySolo || m.solo);
}

void addTrack (const float* mono, float* left, float* right, int numSamples, float gainL, float gainR) noexcept
{
    juce::FloatVectorOperations::addWithMultiply (left, mono, gainL, numSamples);
    juce::FloatVectorOperations::addWithMultiply (right, mono, gainR, numSamples);
}

juce::Result renderToFile (const TakeInfo& take, const std::vector<TrackMix>& mix, const juce::File& output,
                           std::function<bool (double)> progress)
{
    if (take.trackFiles.isEmpty())
        return juce::Result::fail ("Take has no tracks");

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;
    juce::int64 length = 0;
    double sampleRate = take.sampleRate;

    for (const auto& f : take.trackFiles)
    {
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
        if (r == nullptr)
            return juce::Result::fail ("Cannot read " + f.getFileName());
        length = std::max (length, r->lengthInSamples);
        if (sampleRate <= 0.0) sampleRate = r->sampleRate;
        readers.push_back (std::move (r));
    }

    output.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (output);
    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
        return juce::Result::fail ("Cannot write " + output.getFullPathName());

    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (sampleRate)
                                                                               .withNumChannels (2)
                                                                               .withBitsPerSample (24));
    if (writer == nullptr)
        return juce::Result::fail ("Cannot create WAV writer");

    constexpr int block = 8192;
    juce::AudioBuffer<float> trackBuf (1, block), mixBuf (2, block);

    std::vector<TrackMix> fullMix (readers.size());
    for (size_t t = 0; t < fullMix.size() && t < mix.size(); ++t)
        fullMix[t] = mix[t];

    for (juce::int64 pos = 0; pos < length; pos += block)
    {
        const int n = (int) std::min<juce::int64> (block, length - pos);
        mixBuf.clear();

        for (size_t t = 0; t < readers.size(); ++t)
        {
            const TrackMix& m = fullMix[t];
            if (! audible (fullMix, t))
                continue;

            trackBuf.clear();
            readers[t]->read (&trackBuf, 0, n, pos, true, false);
            float l, r;
            panGains (m.pan, l, r);
            const float g = faderGain (m.gainDb);
            addTrack (trackBuf.getReadPointer (0), mixBuf.getWritePointer (0), mixBuf.getWritePointer (1), n, g * l, g * r);
        }

        if (! writer->writeFromAudioSampleBuffer (mixBuf, 0, n))
            return juce::Result::fail ("Write failed (disk full?)");

        if (progress && ! progress ((double) (pos + n) / (double) length))
        {
            writer.reset();
            output.deleteFile();
            return juce::Result::fail ("Cancelled");
        }
    }

    return juce::Result::ok();
}

} // namespace takemix
} // namespace liverig
