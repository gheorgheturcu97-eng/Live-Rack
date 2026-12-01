#include "TakeMixerWindow.h"
#include "LiveRigLookAndFeel.h"

#include "engine/DeviceDiscovery.h"

namespace liverig
{

using P = LiveRigLookAndFeel::Palette;

//==============================================================================
/** Plays the take's tracks through a monitoring device, mixed with the live
    fader settings. Lives entirely outside the live engine. */
class TakePlayer final : public juce::AudioIODeviceCallback
{
public:
    TakePlayer (const TakeInfo& take, juce::AudioFormatManager& formats)
    {
        readThread.startThread();
        for (const auto& f : take.trackFiles)
        {
            if (auto* r = formats.createReaderFor (f))
            {
                length = std::max (length, r->lengthInSamples);
                sampleRate = r->sampleRate;
                auto buffered = std::make_unique<juce::BufferingAudioReader> (r, readThread, (int) (r->sampleRate * 4));
                buffered->setReadTimeout (0); // never wait on the playback thread
                readers.push_back (std::move (buffered));
            }
            else
            {
                readers.push_back (nullptr);
            }
            states.push_back (std::make_unique<TrackMixState>());
        }
    }

    ~TakePlayer() override { readThread.stopThread (2000); }

    void audioDeviceAboutToStart (juce::AudioIODevice* d) override
    {
        trackBuffer.setSize (1, juce::jmax (4096, d->getCurrentBufferSizeSamples() * 2));
        deviceRate = d->getCurrentSampleRate();
    }
    void audioDeviceStopped() override {}

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outs, int numOuts, int n,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOuts; ++c)
            if (outs[c] != nullptr) juce::FloatVectorOperations::clear (outs[c], n);

        if (! playing.load() || numOuts < 1 || n > trackBuffer.getNumSamples())
            return;

        const auto pos = position.load();
        if (pos >= length) { playing = false; return; }

        float* left = outs[0];
        float* right = numOuts > 1 ? outs[1] : outs[0];

        for (size_t t = 0; t < readers.size(); ++t)
        {
            auto& st = *states[t];
            if (readers[t] == nullptr || ! st.audible.load())
                continue;
            trackBuffer.clear();
            readers[t]->read (&trackBuffer, 0, n, pos, true, false);
            const float g = st.gain.load();
            takemix::addTrack (trackBuffer.getReadPointer (0), left, right, n, g * st.panL.load(), g * st.panR.load());
        }

        position = pos + n;
    }

    std::vector<std::unique_ptr<TrackMixState>> states;
    std::atomic<bool> playing { false };
    std::atomic<juce::int64> position { 0 };
    juce::int64 length = 0;
    double sampleRate = 48000.0, deviceRate = 48000.0;

private:
    juce::TimeSliceThread readThread { "LiveRig take reader" };
    std::vector<std::unique_ptr<juce::BufferingAudioReader>> readers;
    juce::AudioBuffer<float> trackBuffer;
};

//==============================================================================
class TakeMixerWindow::Content final : public juce::Component, private juce::Timer
{
public:
    explicit Content (const TakeInfo& t) : take (t), thumbCache (64)
    {
        formats.registerBasicFormats();
        player = std::make_unique<TakePlayer> (take, formats);
        mix = TrackMix::fromVar (take.mix, (size_t) take.trackFiles.size());

        for (int i = 0; i < take.trackFiles.size(); ++i)
        {
            auto* lane = lanes.add (new Lane (*this, i));
            laneHolder.addAndMakeVisible (lane);
        }
        applyMix();

        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&laneHolder, false);
        viewport.setScrollBarsShown (true, false);

        for (auto* b : { &playButton, &stopButton, &exportButton, &folderButton })
            addAndMakeVisible (*b);
        addAndMakeVisible (position);
        addAndMakeVisible (deviceBox);
        addAndMakeVisible (info);

        playButton.onClick = [this] { togglePlay(); };
        stopButton.onClick = [this] { player->playing = false; player->position = 0; };
        folderButton.onClick = [this] { take.folder.revealToUser(); };
        exportButton.onClick = [this] { exportMix(); };

        position.setRange (0.0, juce::jmax (1.0, (double) player->length), 1.0);
        position.setSliderStyle (juce::Slider::LinearBar);
        position.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        position.onDragEnd = [this] { player->position = (juce::int64) position.getValue(); };
        position.setColour (juce::Slider::trackColourId, P::amber.withAlpha (0.35f));

        // Monitoring outputs only: never an Allen & Heath Qu (PA path).
        if (auto* type = monitorDm.getAvailableDeviceTypes()[0])
        {
            type->scanForDevices();
            int id = 1;
            for (auto& name : type->getDeviceNames (false))
                if (! discovery::isLikelyAllenHeathQu (name))
                    deviceBox.addItem (name, id++);
        }
        deviceBox.setTextWhenNothingSelected ("Choose headphones / speakers");
        deviceBox.setTooltip ("Where to listen to this recording. The mixer (QU) is never offered, so playback can't reach the PA.");
        if (deviceBox.getNumItems() > 0) deviceBox.setSelectedItemIndex (0, juce::dontSendNotification);

        info.setColour (juce::Label::textColourId, P::creamDim);
        updateInfo();
        startTimerHz (20);
        setSize (1100, 120 + juce::jmin (8, lanes.size()) * kLaneHeight);
    }

    ~Content() override
    {
        stopTimer();
        monitorDm.removeAudioCallback (player.get());
        monitorDm.closeAudioDevice();
        saveMix();
    }

    juce::AudioThumbnailCache& getThumbCache() { return thumbCache; }
    juce::AudioFormatManager& getFormats() { return formats; }

    void mixChanged()
    {
        applyMix();
        mixDirty = true;
    }

    void paint (juce::Graphics& g) override
    {
        LiveRigLookAndFeel::drawBackground (g, getLocalBounds());
        LiveRigLookAndFeel::drawEngravedLabel (g, take.title + "   " + juce::String (take.trackFiles.size()) + " tracks",
                                               { 14, 8, getWidth() - 28, 18 });
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        r.removeFromTop (22);
        auto bar = r.removeFromTop (34);
        playButton.setBounds (bar.removeFromLeft (90).reduced (2));
        stopButton.setBounds (bar.removeFromLeft (70).reduced (2));
        exportButton.setBounds (bar.removeFromRight (130).reduced (2));
        folderButton.setBounds (bar.removeFromRight (110).reduced (2));
        deviceBox.setBounds (bar.removeFromRight (240).reduced (2));
        info.setBounds (bar.removeFromRight (230));
        position.setBounds (bar.reduced (6, 6));
        r.removeFromTop (8);
        viewport.setBounds (r);
        laneHolder.setSize (viewport.getMaximumVisibleWidth(), lanes.size() * kLaneHeight);
        for (int i = 0; i < lanes.size(); ++i)
            lanes[i]->setBounds (0, i * kLaneHeight, laneHolder.getWidth(), kLaneHeight);
    }

    static constexpr int kLaneHeight = 70;

    double playheadProportion() const
    {
        return player->length > 0 ? (double) player->position.load() / (double) player->length : 0.0;
    }

    void seekTo (double proportion)
    {
        player->position = (juce::int64) (juce::jlimit (0.0, 1.0, proportion) * (double) player->length);
    }

    std::vector<TrackMix> mix;
    TakeInfo take;

private:
    /** One track: name, mute/solo, fader, pan, waveform. */
    struct Lane final : public juce::Component, private juce::ChangeListener
    {
        Lane (Content& o, int i)
            : owner (o), index (i), thumb (512, o.getFormats(), o.getThumbCache())
        {
            thumb.setSource (new juce::FileInputSource (o.take.trackFiles[i]));
            thumb.addChangeListener (this);

            name.setText (o.take.trackNames[i], juce::dontSendNotification);
            name.setColour (juce::Label::textColourId, P::cream);
            name.setFont (juce::FontOptions (13.0f, juce::Font::bold));

            for (auto* b : { &mute, &solo })
            {
                b->setClickingTogglesState (true);
                addAndMakeVisible (b);
            }
            mute.setColour (juce::TextButton::buttonOnColourId, P::ledAmber.darker (0.2f));
            solo.setColour (juce::TextButton::buttonOnColourId, P::ledGreen.darker (0.3f));
            mute.setToggleState (o.mix[(size_t) i].mute, juce::dontSendNotification);
            solo.setToggleState (o.mix[(size_t) i].solo, juce::dontSendNotification);
            mute.onClick = [this] { owner.mix[(size_t) index].mute = mute.getToggleState(); owner.mixChanged(); };
            solo.onClick = [this] { owner.mix[(size_t) index].solo = solo.getToggleState(); owner.mixChanged(); };

            fader.setRange (-60.0, 12.0, 0.5);
            fader.setSkewFactorFromMidPoint (-12.0);
            fader.setValue (o.mix[(size_t) i].gainDb <= -60.0f ? -60.0 : o.mix[(size_t) i].gainDb, juce::dontSendNotification);
            fader.setDoubleClickReturnValue (true, 0.0);
            fader.setTextValueSuffix (" dB");
            fader.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 20);
            fader.onValueChange = [this] { owner.mix[(size_t) index].gainDb = (float) fader.getValue(); owner.mixChanged(); };

            pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            pan.setRange (-1.0, 1.0, 0.01);
            pan.setValue (o.mix[(size_t) i].pan, juce::dontSendNotification);
            pan.setDoubleClickReturnValue (true, 0.0);
            pan.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            pan.setTooltip ("Pan (double-click = centre)");
            pan.onValueChange = [this] { owner.mix[(size_t) index].pan = (float) pan.getValue(); owner.mixChanged(); };

            for (auto* c : std::initializer_list<juce::Component*> { &name, &fader, &pan })
                addAndMakeVisible (c);
        }

        ~Lane() override { thumb.removeChangeListener (this); }

        void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }

        juce::Rectangle<int> waveArea() const { return getLocalBounds().withTrimmedLeft (330).reduced (4, 6); }

        void resized() override
        {
            auto r = getLocalBounds().removeFromLeft (326).reduced (8, 6);
            auto top = r.removeFromTop (24);
            solo.setBounds (top.removeFromRight (30));
            top.removeFromRight (4);
            mute.setBounds (top.removeFromRight (30));
            name.setBounds (top);
            r.removeFromTop (4);
            pan.setBounds (r.removeFromRight (30));
            fader.setBounds (r);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (juce::Colour (0xff15110d));
            g.fillRect (getLocalBounds().removeFromLeft (326).reduced (2, 1));
            auto wave = waveArea();
            g.setColour (juce::Colour (0xff0c0a08));
            g.fillRect (wave);
            const bool heard = takemix::audible (owner.mix, (size_t) index);
            g.setColour ((heard ? P::amber : P::creamDim).withAlpha (heard ? 0.85f : 0.35f));
            if (thumb.getTotalLength() > 0.0)
                thumb.drawChannel (g, wave, 0.0, thumb.getTotalLength(), 0, 1.0f);
            else
                g.drawText ("loading...", wave, juce::Justification::centred);
            g.setColour (P::brassDark);
            g.drawRect (wave);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            auto wave = waveArea();
            if (wave.contains (e.getPosition()))
                owner.seekTo ((double) (e.x - wave.getX()) / (double) wave.getWidth());
        }

        Content& owner;
        int index;
        juce::AudioThumbnail thumb;
        juce::Label name;
        juce::TextButton mute { "M" }, solo { "S" };
        juce::Slider fader { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight },
                     pan { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    };

    /** Playhead drawn over all lanes. */
    void paintOverChildren (juce::Graphics& g) override
    {
        if (lanes.isEmpty()) return;
        auto wave = lanes[0]->waveArea();
        const auto origin = viewport.getBounds().getTopLeft() - viewport.getViewPosition();
        const int x = origin.x + wave.getX() + (int) (playheadProportion() * wave.getWidth());
        g.setColour (P::cream.withAlpha (0.9f));
        g.drawVerticalLine (x, (float) viewport.getY(), (float) viewport.getBottom());
    }

    void applyMix()
    {
        bool anySolo = false;
        for (auto& m : mix) anySolo |= m.solo;
        for (size_t t = 0; t < mix.size() && t < player->states.size(); ++t)
            player->states[t]->set (mix[t], anySolo);
        for (auto* l : lanes) l->repaint();
    }

    void saveMix()
    {
        if (mixDirty)
        {
            take.saveMix (TrackMix::toVar (mix));
            mixDirty = false;
        }
    }

    void togglePlay()
    {
        if (player->playing.load())
        {
            player->playing = false;
            return;
        }

        const auto deviceName = deviceBox.getText();
        if (deviceName.isEmpty())
        {
            info.setText ("Choose where to listen first.", juce::dontSendNotification);
            return;
        }

        if (monitorDm.getCurrentAudioDevice() == nullptr || monitorDm.getCurrentAudioDevice()->getName() != deviceName)
        {
            monitorDm.removeAudioCallback (player.get());
            juce::AudioDeviceManager::AudioDeviceSetup setup;
            setup.outputDeviceName = deviceName;
            setup.inputDeviceName = {};
            setup.sampleRate = player->sampleRate;
            setup.useDefaultInputChannels = false;
            setup.useDefaultOutputChannels = true;
            const auto err = monitorDm.initialise (0, 2, nullptr, false, deviceName, &setup);
            if (err.isNotEmpty() || monitorDm.getCurrentAudioDevice() == nullptr)
            {
                info.setText ("Cannot open " + deviceName + ": " + err, juce::dontSendNotification);
                return;
            }
            monitorDm.addAudioCallback (player.get());
        }

        if (player->position.load() >= player->length)
            player->position = 0;
        player->playing = true;
    }

    void exportMix()
    {
        saveMix();
        const auto out = take.folder.getChildFile ("Mix.wav");
        info.setText ("Exporting...", juce::dontSendNotification);
        juce::Component::SafePointer<Content> safe (this);
        auto takeCopy = take;
        auto mixCopy = mix;

        juce::Thread::launch ([safe, takeCopy, mixCopy, out]
        {
            auto result = takemix::renderToFile (takeCopy, mixCopy, out);
            juce::MessageManager::callAsync ([safe, result, out]
            {
                if (safe == nullptr) return;
                safe->info.setText (result.wasOk() ? "Saved " + out.getFileName() + " (stereo WAV)"
                                                   : "Export failed: " + result.getErrorMessage(),
                                    juce::dontSendNotification);
                if (result.wasOk()) out.revealToUser();
            });
        });
    }

    void updateInfo()
    {
        const double sr = player->sampleRate > 0 ? player->sampleRate : 48000.0;
        auto fmt = [] (double s) { return juce::String::formatted ("%02d:%02d", (int) s / 60, (int) s % 60); };
        info.setText (fmt ((double) player->position.load() / sr) + " / " + fmt ((double) player->length / sr)
                          + (take.droppedBlocks > 0 ? "   (" + juce::String ((juce::int64) take.droppedBlocks) + " dropped blocks)" : ""),
                      juce::dontSendNotification);
    }

    void timerCallback() override
    {
        playButton.setButtonText (player->playing.load() ? "Pause" : "Play");
        if (! position.isMouseButtonDown())
            position.setValue ((double) player->position.load(), juce::dontSendNotification);
        if (player->playing.load() || ! info.getText().startsWith ("Export") && ! info.getText().startsWith ("Saved") && ! info.getText().startsWith ("Cannot") && ! info.getText().startsWith ("Choose"))
            updateInfo();
        repaint (viewport.getBounds());
        if (++saveCounter >= 40) { saveCounter = 0; saveMix(); }
    }

    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbCache;
    std::unique_ptr<TakePlayer> player;
    juce::AudioDeviceManager monitorDm;
    juce::OwnedArray<Lane> lanes;
    juce::Viewport viewport;
    juce::Component laneHolder;
    juce::TextButton playButton { "Play" }, stopButton { "Stop" }, exportButton { "Export mix" }, folderButton { "Show files" };
    juce::Slider position { juce::Slider::LinearBar, juce::Slider::NoTextBox };
    juce::ComboBox deviceBox;
    juce::Label info;
    bool mixDirty = false;
    int saveCounter = 0;
};

//==============================================================================
TakeMixerWindow::TakeMixerWindow (const TakeInfo& take)
    : DocumentWindow ("Recording - " + take.title, P::bgBottom, allButtons)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new Content (take), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

TakeMixerWindow::~TakeMixerWindow() = default;

} // namespace liverig
