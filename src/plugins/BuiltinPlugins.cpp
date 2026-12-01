#include "BuiltinPlugins.h"

#include <array>
#include <cmath>

namespace liverig::builtin
{

namespace
{

constexpr int kMaxCh = 2;

//==============================================================================
/** RBJ biquad, transposed direct form II. Coefficients computed in place. */
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::array<float, kMaxCh> z1 {}, z2 {};

    void reset() noexcept { z1.fill (0.0f); z2.fill (0.0f); }

    float process (float x, int ch) noexcept
    {
        const float y = b0 * x + z1[(size_t) ch];
        z1[(size_t) ch] = b1 * x - a1 * y + z2[(size_t) ch];
        z2[(size_t) ch] = b2 * x - a2 * y;
        return y;
    }

    enum class Type { highPass, lowShelf, peak, highShelf, bandPass };

    void set (Type type, double sr, double freq, double q, double gainDb) noexcept
    {
        freq = juce::jlimit (10.0, sr * 0.45, freq);
        const double w0 = juce::MathConstants<double>::twoPi * freq / sr;
        const double cw = std::cos (w0), sw = std::sin (w0);
        const double A = std::pow (10.0, gainDb / 40.0);
        double nb0 = 1, nb1 = 0, nb2 = 0, na0 = 1, na1 = 0, na2 = 0;

        switch (type)
        {
            case Type::highPass:
            {
                const double alpha = sw / (2.0 * q);
                nb0 = (1 + cw) / 2; nb1 = -(1 + cw); nb2 = (1 + cw) / 2;
                na0 = 1 + alpha; na1 = -2 * cw; na2 = 1 - alpha;
                break;
            }
            case Type::bandPass: // constant 0 dB peak gain
            {
                const double alpha = sw / (2.0 * q);
                nb0 = alpha; nb1 = 0; nb2 = -alpha;
                na0 = 1 + alpha; na1 = -2 * cw; na2 = 1 - alpha;
                break;
            }
            case Type::peak:
            {
                const double alpha = sw / (2.0 * q);
                nb0 = 1 + alpha * A; nb1 = -2 * cw; nb2 = 1 - alpha * A;
                na0 = 1 + alpha / A; na1 = -2 * cw; na2 = 1 - alpha / A;
                break;
            }
            case Type::lowShelf:
            case Type::highShelf:
            {
                const double alpha = sw / 2.0 * std::sqrt (2.0); // shelf slope S = 1
                const double sA = 2.0 * std::sqrt (A) * alpha;
                if (type == Type::lowShelf)
                {
                    nb0 = A * ((A + 1) - (A - 1) * cw + sA);
                    nb1 = 2 * A * ((A - 1) - (A + 1) * cw);
                    nb2 = A * ((A + 1) - (A - 1) * cw - sA);
                    na0 = (A + 1) + (A - 1) * cw + sA;
                    na1 = -2 * ((A - 1) + (A + 1) * cw);
                    na2 = (A + 1) + (A - 1) * cw - sA;
                }
                else
                {
                    nb0 = A * ((A + 1) + (A - 1) * cw + sA);
                    nb1 = -2 * A * ((A - 1) + (A + 1) * cw);
                    nb2 = A * ((A + 1) + (A - 1) * cw - sA);
                    na0 = (A + 1) - (A - 1) * cw + sA;
                    na1 = 2 * ((A - 1) - (A + 1) * cw);
                    na2 = (A + 1) - (A - 1) * cw - sA;
                }
                break;
            }
        }

        b0 = (float) (nb0 / na0); b1 = (float) (nb1 / na0); b2 = (float) (nb2 / na0);
        a1 = (float) (na1 / na0); a2 = (float) (na2 / na0);
    }
};

inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept  { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

/** One-pole smoothing coefficient for a time constant in ms. */
inline float timeCoeff (float ms, double sr) noexcept
{
    return (float) std::exp (-1.0 / (std::max (0.01, (double) ms) * 0.001 * sr));
}

//==============================================================================
/** Common plugin plumbing: parameters, state, description, mono/stereo buses. */
class BuiltinBase : public juce::AudioPluginInstance
{
public:
    explicit BuiltinBase (juce::String pluginName)
        : juce::AudioPluginInstance (BusesProperties()
                                         .withInput ("In", juce::AudioChannelSet::stereo(), true)
                                         .withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
          name (std::move (pluginName))
    {
    }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto in = l.getMainInputChannelSet();
        return in == l.getMainOutputChannelSet()
            && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }

    const juce::String getName() const override { return name; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; } // LiveRig shows a generic editor
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void releaseResources() override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("LiveRigBuiltin");
        xml.setAttribute ("plugin", name);
        for (auto* p : getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                xml.setAttribute (rp->getParameterID(), (double) rp->convertFrom0to1 (rp->getValue()));
        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            for (auto* p : getParameters())
                if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                    if (xml->hasAttribute (rp->getParameterID()))
                        rp->setValueNotifyingHost (rp->convertTo0to1 ((float) xml->getDoubleAttribute (rp->getParameterID())));
    }

    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = name;
        d.descriptiveName = description;
        d.pluginFormatName = kFormatName;
        d.category = category;
        d.manufacturerName = "LiveRig";
        d.version = "1.0";
        d.fileOrIdentifier = "liverig:" + name;
        d.uniqueId = d.deprecatedUid = name.hashCode();
        d.isInstrument = false;
        d.numInputChannels = 2;
        d.numOutputChannels = 2;
    }

    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr > 0.0 ? sr : 48000.0;
        prepare();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const int nch = juce::jmin (kMaxCh, buffer.getNumChannels());
        if (nch > 0)
            process (buffer.getArrayOfWritePointers(), nch, buffer.getNumSamples());
    }

protected:
    juce::AudioParameterFloat* addFloat (const juce::String& id, const juce::String& label,
                                         float min, float max, float def, float skewCentre, const juce::String& unit)
    {
        juce::NormalisableRange<float> range (min, max);
        if (skewCentre > min && skewCentre < max)
            range.setSkewForCentre (skewCentre);
        const int decimals = (unit == "Hz" || unit == "%") ? 0 : (max - min <= 1.0f ? 2 : 1);
        auto attributes = juce::AudioParameterFloatAttributes()
                              .withLabel (unit)
                              .withStringFromValueFunction ([decimals] (float v, int) { return juce::String (v, decimals); });
        auto param = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, label, range, def, attributes);
        auto* raw = param.get();
        addHostedParameter (std::move (param)); // AudioPluginInstance only accepts hosted parameters
        return raw;
    }

    virtual void prepare() = 0;
    virtual void process (float* const* data, int numChannels, int numSamples) noexcept = 0;

    juce::String name, description, category = "Effect";
    double sampleRate = 48000.0;
};

//==============================================================================
class VoiceEq final : public BuiltinBase
{
public:
    VoiceEq() : BuiltinBase ("LR Voice EQ")
    {
        description = "High-pass + low shelf + presence peak + air shelf, tuned for voices";
        category = "EQ";
        hpFreq   = addFloat ("hpf",      "High-pass",      20.0f, 400.0f, 90.0f, 100.0f, "Hz");
        lowFreq  = addFloat ("lowFreq",  "Low freq",       60.0f, 500.0f, 200.0f, 200.0f, "Hz");
        lowGain  = addFloat ("lowGain",  "Low gain",      -15.0f, 15.0f, 0.0f, 0.0f, "dB");
        midFreq  = addFloat ("midFreq",  "Presence freq", 300.0f, 8000.0f, 3000.0f, 2000.0f, "Hz");
        midGain  = addFloat ("midGain",  "Presence gain", -15.0f, 15.0f, 0.0f, 0.0f, "dB");
        midQ     = addFloat ("midQ",     "Presence Q",     0.3f, 6.0f, 1.0f, 1.0f, "");
        highFreq = addFloat ("highFreq", "Air freq",     2000.0f, 16000.0f, 10000.0f, 8000.0f, "Hz");
        highGain = addFloat ("highGain", "Air gain",      -15.0f, 15.0f, 0.0f, 0.0f, "dB");
        output   = addFloat ("output",   "Output",        -18.0f, 18.0f, 0.0f, 0.0f, "dB");
    }

private:
    void prepare() override
    {
        for (auto* f : { &hp1, &hp2, &low, &mid, &high }) f->reset();
        cached.fill (-1.0f);
    }

    void updateIfChanged() noexcept
    {
        const std::array<float, 9> now { hpFreq->get(), lowFreq->get(), lowGain->get(), midFreq->get(), midGain->get(),
                                         midQ->get(), highFreq->get(), highGain->get(), output->get() };
        if (now == cached) return;
        cached = now;
        // 4th-order (24 dB/oct) Butterworth high-pass from two biquads
        hp1.set (Biquad::Type::highPass, sampleRate, now[0], 0.5412, 0);
        hp2.set (Biquad::Type::highPass, sampleRate, now[0], 1.3066, 0);
        low.set (Biquad::Type::lowShelf, sampleRate, now[1], 0.707, now[2]);
        mid.set (Biquad::Type::peak, sampleRate, now[3], now[5], now[4]);
        high.set (Biquad::Type::highShelf, sampleRate, now[6], 0.707, now[7]);
        outGain = dbToGain (now[8]);
    }

    void process (float* const* data, int nch, int n) noexcept override
    {
        updateIfChanged();
        for (int c = 0; c < nch; ++c)
        {
            auto* d = data[c];
            for (int i = 0; i < n; ++i)
                d[i] = outGain * high.process (mid.process (low.process (hp2.process (hp1.process (d[i], c), c), c), c), c);
        }
    }

    juce::AudioParameterFloat *hpFreq, *lowFreq, *lowGain, *midFreq, *midGain, *midQ, *highFreq, *highGain, *output;
    Biquad hp1, hp2, low, mid, high;
    std::array<float, 9> cached {};
    float outGain = 1.0f;
};

//==============================================================================
/** Feed-forward peak compressor, soft knee, stereo-linked. */
class Compressor final : public BuiltinBase
{
public:
    Compressor() : BuiltinBase ("LR Compressor")
    {
        description = "Vocal compressor: soft knee, stereo-linked";
        category = "Dynamics";
        threshold = addFloat ("threshold", "Threshold", -60.0f, 0.0f, -20.0f, -20.0f, "dB");
        ratio     = addFloat ("ratio",     "Ratio",       1.0f, 20.0f, 3.0f, 4.0f, ":1");
        attack    = addFloat ("attack",    "Attack",      0.1f, 100.0f, 5.0f, 10.0f, "ms");
        release   = addFloat ("release",   "Release",    10.0f, 1000.0f, 120.0f, 150.0f, "ms");
        knee      = addFloat ("knee",      "Knee",        0.0f, 12.0f, 6.0f, 6.0f, "dB");
        makeup    = addFloat ("makeup",    "Makeup",      0.0f, 24.0f, 0.0f, 6.0f, "dB");
    }

private:
    void prepare() override { envDb = 0.0f; }

    static float gainReductionDb (float inDb, float thr, float r, float kneeDb) noexcept
    {
        const float over = inDb - thr;
        const float slope = 1.0f - 1.0f / r;
        if (kneeDb > 0.0f && std::abs (over) <= kneeDb * 0.5f)
        {
            const float x = over + kneeDb * 0.5f;
            return slope * x * x / (2.0f * kneeDb);
        }
        return over > 0.0f ? slope * over : 0.0f;
    }

    void process (float* const* data, int nch, int n) noexcept override
    {
        const float thr = threshold->get(), r = ratio->get(), k = knee->get();
        const float att = timeCoeff (attack->get(), sampleRate), rel = timeCoeff (release->get(), sampleRate);
        const float mk = dbToGain (makeup->get());

        for (int i = 0; i < n; ++i)
        {
            float peak = 0.0f;
            for (int c = 0; c < nch; ++c) peak = std::max (peak, std::abs (data[c][i]));

            const float target = gainReductionDb (gainToDb (peak), thr, r, k);
            const float coeff = target > envDb ? att : rel; // reduction rising = attack
            envDb = target + coeff * (envDb - target);

            const float g = dbToGain (-envDb) * mk;
            for (int c = 0; c < nch; ++c) data[c][i] *= g;
        }
    }

    juce::AudioParameterFloat *threshold, *ratio, *attack, *release, *knee, *makeup;
    float envDb = 0.0f; // current gain reduction (dB, >= 0)
};

//==============================================================================
/** Dynamic-EQ de-esser: a wide band-pass around the sibilance region is
    both the detector and the band that gets turned down
    (out = x - band * (1 - g)). At the band centre the band-pass has 0 dB gain
    and 0 phase, so the reduction there is exact; when nothing triggers, the
    output is identical to the input. */
class DeEsser final : public BuiltinBase
{
public:
    DeEsser() : BuiltinBase ("LR De-Esser")
    {
        description = "De-esser for S / SH sounds (dynamic band reduction)";
        category = "Dynamics";
        freq      = addFloat ("freq",      "Frequency", 3000.0f, 12000.0f, 7000.0f, 6000.0f, "Hz");
        threshold = addFloat ("threshold", "Threshold", -60.0f, 0.0f, -30.0f, -30.0f, "dB");
        range     = addFloat ("range",     "Max reduction", 0.0f, 24.0f, 10.0f, 10.0f, "dB");
    }

private:
    void prepare() override
    {
        band.reset();
        cachedFreq = -1.0f; envDb = 0.0f;
    }

    void process (float* const* data, int nch, int n) noexcept override
    {
        if (freq->get() != cachedFreq)
        {
            cachedFreq = freq->get();
            band.set (Biquad::Type::bandPass, sampleRate, cachedFreq, 0.8, 0); // ~1.7 octaves wide
        }

        const float thr = threshold->get(), maxRed = range->get();
        const float att = timeCoeff (0.5f, sampleRate), rel = timeCoeff (60.0f, sampleRate);

        for (int i = 0; i < n; ++i)
        {
            float level = 0.0f;
            std::array<float, kMaxCh> b {};
            for (int c = 0; c < nch; ++c)
            {
                b[(size_t) c] = band.process (data[c][i], c);
                level = std::max (level, std::abs (b[(size_t) c]));
            }

            const float target = juce::jlimit (0.0f, maxRed, gainToDb (level) - thr);
            const float coeff = target > envDb ? att : rel;
            envDb = target + coeff * (envDb - target);

            const float reduce = 1.0f - dbToGain (-envDb); // 0 = no change
            for (int c = 0; c < nch; ++c)
                data[c][i] -= b[(size_t) c] * reduce;
        }
    }

    juce::AudioParameterFloat *freq, *threshold, *range;
    Biquad band;
    float cachedFreq = -1.0f, envDb = 0.0f;
};

//==============================================================================
/** Noise gate with hold and limited range (never fully closed by default). */
class Gate final : public BuiltinBase
{
public:
    Gate() : BuiltinBase ("LR Gate")
    {
        description = "Noise gate with hold and range";
        category = "Dynamics";
        threshold = addFloat ("threshold", "Threshold", -80.0f, 0.0f, -50.0f, -40.0f, "dB");
        range     = addFloat ("range",     "Range",       0.0f, 80.0f, 20.0f, 20.0f, "dB");
        attack    = addFloat ("attack",    "Attack",      0.1f, 50.0f, 1.0f, 5.0f, "ms");
        hold      = addFloat ("hold",      "Hold",        0.0f, 500.0f, 80.0f, 100.0f, "ms");
        release   = addFloat ("release",   "Release",    10.0f, 1000.0f, 150.0f, 150.0f, "ms");
    }

private:
    void prepare() override { gainDb = 0.0f; holdSamples = 0; }

    void process (float* const* data, int nch, int n) noexcept override
    {
        const float thrGain = dbToGain (threshold->get());
        const float closedDb = -range->get();
        const float att = timeCoeff (attack->get(), sampleRate), rel = timeCoeff (release->get(), sampleRate);
        const int holdLen = (int) (hold->get() * 0.001f * (float) sampleRate);

        for (int i = 0; i < n; ++i)
        {
            float peak = 0.0f;
            for (int c = 0; c < nch; ++c) peak = std::max (peak, std::abs (data[c][i]));

            if (peak >= thrGain) holdSamples = holdLen;
            const bool open = peak >= thrGain || holdSamples-- > 0;
            const float target = open ? 0.0f : closedDb;
            const float coeff = target > gainDb ? att : rel;
            gainDb = target + coeff * (gainDb - target);

            const float g = dbToGain (gainDb);
            for (int c = 0; c < nch; ++c) data[c][i] *= g;
        }
    }

    juce::AudioParameterFloat *threshold, *range, *attack, *hold, *release;
    float gainDb = 0.0f;
    int holdSamples = 0;
};

//==============================================================================
class Reverb final : public BuiltinBase
{
public:
    Reverb() : BuiltinBase ("LR Reverb")
    {
        description = "Room / hall reverb (Freeverb-style, JUCE)";
        category = "Reverb";
        size    = addFloat ("size",    "Room size", 0.0f, 1.0f, 0.5f, 0.5f, "");
        damping = addFloat ("damping", "Damping",   0.0f, 1.0f, 0.5f, 0.5f, "");
        mix     = addFloat ("mix",     "Mix",       0.0f, 100.0f, 15.0f, 25.0f, "%");
        width   = addFloat ("width",   "Width",     0.0f, 1.0f, 1.0f, 0.5f, "");
    }

    double getTailLengthSeconds() const override { return 3.0; }

private:
    void prepare() override
    {
        reverb.setSampleRate (sampleRate); // allocates: only here, never in process()
        reverb.reset();
    }

    void process (float* const* data, int nch, int n) noexcept override
    {
        juce::Reverb::Parameters p;
        p.roomSize = size->get();
        p.damping = damping->get();
        p.wetLevel = mix->get() / 100.0f;
        p.dryLevel = 1.0f - p.wetLevel * 0.5f;
        p.width = width->get();
        reverb.setParameters (p);

        if (nch == 2) reverb.processStereo (data[0], data[1], n);
        else          reverb.processMono (data[0], n);
    }

    juce::AudioParameterFloat *size, *damping, *mix, *width;
    juce::Reverb reverb;
};

const juce::StringArray& names()
{
    static const juce::StringArray n { "LR Gate", "LR Voice EQ", "LR De-Esser", "LR Compressor", "LR Reverb" };
    return n;
}

} // namespace

//==============================================================================
std::unique_ptr<juce::AudioPluginInstance> create (const juce::String& name)
{
    if (name == "LR Voice EQ")   return std::make_unique<VoiceEq>();
    if (name == "LR Compressor") return std::make_unique<Compressor>();
    if (name == "LR De-Esser")   return std::make_unique<DeEsser>();
    if (name == "LR Gate")       return std::make_unique<Gate>();
    if (name == "LR Reverb")     return std::make_unique<Reverb>();
    return nullptr;
}

juce::Array<juce::PluginDescription> descriptions()
{
    juce::Array<juce::PluginDescription> result;
    for (auto& n : names())
        if (auto p = create (n))
        {
            juce::PluginDescription d;
            p->fillInPluginDescription (d);
            result.add (d);
        }
    return result;
}

} // namespace liverig::builtin
