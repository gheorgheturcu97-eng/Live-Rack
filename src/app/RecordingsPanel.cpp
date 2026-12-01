#include "RecordingsPanel.h"
#include "LiveRigLookAndFeel.h"
#include "TakeMixerWindow.h"

namespace liverig
{

using P = LiveRigLookAndFeel::Palette;

static juce::String formatTime (double seconds)
{
    const int s = (int) seconds;
    return juce::String::formatted ("%02d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
}

RecordingsPanel::RecordingsPanel (MultitrackRecorder& r, TakeStreamer& p, Host h)
    : recorder (r), player (p), host (std::move (h))
{
    for (auto* b : { &recButton, &armNamedButton, &armAllButton, &armNoneButton, &openButton, &folderButton, &refreshButton, &playButton })
        addAndMakeVisible (*b);

    playButton.setTooltip ("Virtual soundcheck: plays the selected recording back to the mixer over USB, each track on the "
                           "output with its own channel number. On the QU-32 set those channels' source to USB.");
    playButton.onClick = [this] { togglePlayToMixer(); };

    playPosition.setRange (0.0, 1.0, 0.0);
    playPosition.setColour (juce::Slider::trackColourId, P::amber.withAlpha (0.35f));
    playPosition.onDragEnd = [this]
    {
        if (! player.isLoaded()) return;
        const bool wasPlaying = player.isPlaying();
        player.seekSeconds (playPosition.getValue() * player.getLengthSeconds());
        if (wasPlaying) player.start();
    };
    addAndMakeVisible (playPosition);

    playLabel.setColour (juce::Label::textColourId, P::amber);
    playLabel.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (playLabel);

    recButton.setTooltip ("Start / stop multitrack recording of the armed channels (one WAV per channel)");
    recButton.onClick = [this] { toggleRecording(); };

    armNamedButton.setTooltip ("Arm every channel that has a name in the Channels tab");
    armNamedButton.onClick = [this]
    {
        for (int ch = 0; ch < numChannels; ++ch) armed[(size_t) ch] = host.channelName (ch).isNotEmpty();
        rebuildArmButtons();
        host.settingsChanged();
    };
    armAllButton.onClick = [this]
    {
        for (int ch = 0; ch < numChannels; ++ch) armed[(size_t) ch] = true;
        rebuildArmButtons();
        host.settingsChanged();
    };
    armNoneButton.onClick = [this]
    {
        armed.fill (false);
        rebuildArmButtons();
        host.settingsChanged();
    };

    tapBox.addItem ("Record dry (as from the mixer)", 1);
    tapBox.addItem ("Record after plugins", 2);
    tapBox.setSelectedId (1, juce::dontSendNotification);
    tapBox.setTooltip ("Dry is best for mixing later; 'after plugins' records what the channel's FX chain produces.");
    tapBox.onChange = [this] { host.settingsChanged(); };
    addAndMakeVisible (tapBox);

    timeLabel.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 26.0f, juce::Font::bold));
    timeLabel.setColour (juce::Label::textColourId, P::amber);
    timeLabel.setJustificationType (juce::Justification::centred);
    timeLabel.setText ("00:00:00", juce::dontSendNotification);
    addAndMakeVisible (timeLabel);

    statusLabel.setColour (juce::Label::textColourId, P::creamDim);
    statusLabel.setFont (juce::FontOptions (12.0f));
    statusLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (statusLabel);

    addAndMakeVisible (armViewport);
    armViewport.setViewedComponent (&armHolder, false);
    armViewport.setScrollBarsShown (true, false);

    takeList.setRowHeight (30);
    takeList.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff100d0a));
    takeList.setColour (juce::ListBox::outlineColourId, P::brassDark);
    takeList.setOutlineThickness (1);
    addAndMakeVisible (takeList);

    openButton.onClick = [this] { openMixer (takeList.getSelectedRow()); };
    folderButton.onClick = [this]
    {
        const int row = takeList.getSelectedRow();
        (row >= 0 && row < takes.size() ? takes[row].folder : MultitrackRecorder::defaultRootFolder()).revealToUser();
    };
    refreshButton.onClick = [this] { refreshTakes(); };

    rebuildArmButtons();
    refreshTakes();
    startTimerHz (5);
}

RecordingsPanel::~RecordingsPanel()
{
    stopTimer();
}

juce::String RecordingsPanel::labelFor (int ch) const
{
    const auto name = host.channelName (ch);
    return juce::String (ch + 1) + "  " + (name.isNotEmpty() ? name : juce::String ("Ch " + juce::String (ch + 1)));
}

void RecordingsPanel::setNumChannels (int n)
{
    n = juce::jlimit (0, kMaxChannels, n);
    if (n == numChannels) return;
    numChannels = n;
    rebuildArmButtons();
}

void RecordingsPanel::refreshNames()
{
    for (int ch = 0; ch < armButtons.size(); ++ch)
        armButtons[ch]->setButtonText (labelFor (ch));
}

void RecordingsPanel::rebuildArmButtons()
{
    armButtons.clear();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* b = armButtons.add (new juce::TextButton (labelFor (ch)));
        b->setClickingTogglesState (true);
        b->setToggleState (armed[(size_t) ch], juce::dontSendNotification);
        b->setColour (juce::TextButton::buttonOnColourId, P::dangerRed);
        b->onClick = [this, ch, b]
        {
            armed[(size_t) ch] = b->getToggleState();
            host.settingsChanged();
        };
        b->setEnabled (! recorder.isRecording());
        armHolder.addAndMakeVisible (b);
    }
    resized();
}

void RecordingsPanel::refreshTakes()
{
    takes = TakeInfo::scan (MultitrackRecorder::defaultRootFolder());
    takeList.updateContent();
    takeList.repaint();
}

juce::var RecordingsPanel::getState() const
{
    juce::Array<juce::var> arr;
    for (int ch = 0; ch < kMaxChannels; ++ch)
        if (armed[(size_t) ch]) arr.add (ch);
    auto* o = new juce::DynamicObject();
    o->setProperty ("armed", arr);
    o->setProperty ("tap", tapBox.getSelectedId() == 2 ? "processed" : "dry");
    return juce::var (o);
}

void RecordingsPanel::setState (const juce::var& state)
{
    armed.fill (false);
    if (const auto* arr = state.getProperty ("armed", juce::var()).getArray())
        for (const auto& v : *arr)
            if ((int) v >= 0 && (int) v < kMaxChannels)
                armed[(size_t) (int) v] = true;
    tapBox.setSelectedId (state.getProperty ("tap", "dry").toString() == "processed" ? 2 : 1, juce::dontSendNotification);
    rebuildArmButtons();
}

void RecordingsPanel::togglePlayToMixer()
{
    if (player.isPlaying())
    {
        player.stop();
        return;
    }

    if (recorder.isRecording())
    {
        lastError = "Stop the recording before playing back to the mixer.";
        return;
    }
    if (! host.isEngineRunning())
    {
        lastError = "Open the audio device first (top of the window).";
        return;
    }

    const int row = takeList.getSelectedRow();
    if (row < 0 || row >= takes.size())
    {
        lastError = "Select a recording in the list first.";
        return;
    }

    if (! player.isLoaded() || player.getTitle() != takes[row].title)
    {
        if (auto r = player.load (takes[row], 4096); r.failed())
        {
            lastError = r.getErrorMessage();
            return;
        }
    }

    lastError.clear();
    player.start();
}

void RecordingsPanel::toggleRecording()
{
    if (player.isPlaying())
    {
        lastError = "Stop the playback to the mixer before recording.";
        return;
    }

    if (recorder.isRecording())
    {
        recorder.stop();
        lastError.clear();
        refreshTakes();
        rebuildArmButtons();
        tapBox.setEnabled (true);
        return;
    }

    if (! host.isEngineRunning())
    {
        lastError = "Open the audio device first (top of the window).";
        return;
    }

    MultitrackRecorder::Setup setup;
    setup.rootFolder = MultitrackRecorder::defaultRootFolder();
    setup.sampleRate = host.sampleRate();
    setup.tap = tapBox.getSelectedId() == 2 ? MultitrackRecorder::Tap::processed : MultitrackRecorder::Tap::dry;

    for (int ch = 0; ch < juce::jmin (numChannels, host.numInputs()); ++ch)
        if (armed[(size_t) ch])
        {
            const auto name = host.channelName (ch);
            setup.tracks.push_back ({ ch, name.isNotEmpty() ? name : "Ch " + juce::String (ch + 1) });
        }

    if (auto r = recorder.start (setup); r.failed())
    {
        lastError = r.getErrorMessage();
        return;
    }

    lastError.clear();
    rebuildArmButtons();
    tapBox.setEnabled (false);
}

void RecordingsPanel::openMixer (int row)
{
    if (row < 0 || row >= takes.size()) return;
    if (recorder.isRecording() && takes[row].folder == recorder.getCurrentTakeFolder()) return;
    new TakeMixerWindow (takes[row]); // owns itself; deletes on close
}

void RecordingsPanel::timerCallback()
{
    const bool rec = recorder.isRecording();
    recButton.setButtonText (rec ? "STOP" : "REC");
    recButton.setColour (juce::TextButton::buttonColourId, rec ? P::dangerRed : P::dangerRed.darker (0.6f));
    timeLabel.setText (formatTime (rec ? recorder.getRecordedSeconds() : 0.0), juce::dontSendNotification);

    const bool playing = player.isPlaying();
    playButton.setButtonText (playing ? "Stop playback" : "Play to mixer (USB)");
    playButton.setColour (juce::TextButton::buttonColourId, playing ? P::safeGreen
                                                                    : findColour (juce::TextButton::buttonColourId));
    if (player.isLoaded())
    {
        if (! playPosition.isMouseButtonDown() && player.getLengthSeconds() > 0.0)
            playPosition.setValue (player.getPositionSeconds() / player.getLengthSeconds(), juce::dontSendNotification);
        playLabel.setText ((playing ? juce::String ("PLAYING TO MIXER  ") : juce::String ("Loaded  "))
                               + player.getTitle() + "   " + formatTime (player.getPositionSeconds()) + " / "
                               + formatTime (player.getLengthSeconds())
                               + (player.getUnderruns() > 0 ? "   gaps: " + juce::String ((juce::int64) player.getUnderruns()) : juce::String()),
                           juce::dontSendNotification);
    }
    else
    {
        playLabel.setText ("Select a recording, then 'Play to mixer' for a virtual soundcheck", juce::dontSendNotification);
    }
    timeLabel.setColour (juce::Label::textColourId, rec ? P::ledRed : P::amber);

    int armedCount = 0;
    for (int ch = 0; ch < numChannels; ++ch) armedCount += armed[(size_t) ch] ? 1 : 0;

    juce::String s;
    if (lastError.isNotEmpty())
        s = "! " + lastError;
    else if (rec)
        s << "Recording " << recorder.getNumTracks() << " tracks -> " << recorder.getCurrentTakeFolder().getFileName()
          << (recorder.getDroppedBlocks() > 0 ? "   DROPPED BLOCKS: " + juce::String ((juce::int64) recorder.getDroppedBlocks()) + " (disk too slow)" : juce::String());
    else
        s << armedCount << " channels armed   |   "
          << juce::File::descriptionOfSizeInBytes (MultitrackRecorder::defaultRootFolder().getParentDirectory().getBytesFreeOnVolume())
          << " free   |   " << MultitrackRecorder::defaultRootFolder().getFullPathName();
    statusLabel.setText (s, juce::dontSendNotification);
}

void RecordingsPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= takes.size()) return;
    const auto& t = takes.getReference (row);
    if (selected)
        g.fillAll (P::brass.withAlpha (0.25f));
    g.setColour (P::cream);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (t.title, 10, 0, width / 2, height, juce::Justification::centredLeft);
    g.setColour (P::creamDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (formatTime (t.durationSeconds) + "   " + juce::String (t.trackFiles.size()) + " tracks"
                    + (t.droppedBlocks > 0 ? "   (dropped " + juce::String ((juce::int64) t.droppedBlocks) + ")" : juce::String()),
                width / 2, 0, width / 2 - 10, height, juce::Justification::centredRight);
}

void RecordingsPanel::paint (juce::Graphics& g)
{
    LiveRigLookAndFeel::drawPanel (g, getLocalBounds().toFloat().reduced (2.0f), 6.0f);
    LiveRigLookAndFeel::drawEngravedLabel (g, "Record channels", armCaption);
    LiveRigLookAndFeel::drawEngravedLabel (g, "Recordings (double-click to open the mixer)", takesCaption);
}

void RecordingsPanel::resized()
{
    auto r = getLocalBounds().reduced (12, 10);

    auto top = r.removeFromTop (46);
    recButton.setBounds (top.removeFromLeft (110).reduced (2));
    timeLabel.setBounds (top.removeFromLeft (150));
    tapBox.setBounds (top.reduced (4, 8));

    statusLabel.setBounds (r.removeFromTop (22));
    r.removeFromTop (6);

    auto armBar = r.removeFromTop (28);
    armCaption = armBar.removeFromLeft (200);
    armNoneButton.setBounds (armBar.removeFromRight (70).reduced (2, 0));
    armAllButton.setBounds (armBar.removeFromRight (80).reduced (2, 0));
    armNamedButton.setBounds (armBar.removeFromRight (100).reduced (2, 0));

    auto armArea = r.removeFromTop (getHeight() / 2 - 110);
    armViewport.setBounds (armArea);
    const int cols = 2, rowH = 30;
    const int w = juce::jmax (200, armViewport.getMaximumVisibleWidth());
    armHolder.setSize (w, ((armButtons.size() + cols - 1) / cols) * rowH);
    for (int i = 0; i < armButtons.size(); ++i)
        armButtons[i]->setBounds ((i % cols) * (w / cols) + 2, (i / cols) * rowH + 2, w / cols - 4, rowH - 4);

    r.removeFromTop (8);
    takesCaption = r.removeFromTop (22);
    auto playRow = r.removeFromBottom (54);
    auto playTop = playRow.removeFromTop (30).reduced (0, 2);
    playButton.setBounds (playTop.removeFromLeft (170).reduced (2, 0));
    playPosition.setBounds (playTop.reduced (6, 5));
    playLabel.setBounds (playRow);
    auto buttons = r.removeFromBottom (36).reduced (0, 4);
    openButton.setBounds (buttons.removeFromLeft (120).reduced (2, 0));
    folderButton.setBounds (buttons.removeFromLeft (110).reduced (2, 0));
    refreshButton.setBounds (buttons.removeFromRight (90).reduced (2, 0));
    takeList.setBounds (r);
}

} // namespace liverig
