#include "MainComponent.h"
#include "LiveRigLookAndFeel.h"

#include <cmath>

namespace liverig
{

static constexpr int kNoneId = 1; // "<none>" item in device combos

MainComponent::MainComponent()
{
    for (auto* l : { &typeLabel, &inputLabel, &outputLabel, &rateLabel, &bufferLabel })
    {
        addChildComponent (*l); // text drawn engraved in paint(); label kept for layout + accessibility
    }

    for (auto* c : { &typeBox, &inputBox, &outputBox, &rateBox, &bufferBox })
        addAndMakeVisible (*c);

    for (auto* b : { &rescanButton, &openButton, &closeButton, &driverPanelButton, &pluginsButton, &muteButton, &resetClipsButton, &resetPeaksButton })
        addAndMakeVisible (*b);

    addAndMakeVisible (autoReconnectToggle);
    addAndMakeVisible (startMutedToggle);
    autoReconnectToggle.setToggleState (true, juce::dontSendNotification);
    startMutedToggle.setToggleState (true, juce::dontSendNotification);
    autoReconnectToggle.setTooltip ("If the device disappears, reopen the SAME device when it returns. Never switches to another device.");
    startMutedToggle.setTooltip ("Outputs start muted every time a device is opened.");

    statusText.setMultiLine (true);
    statusText.setReadOnly (true);
    statusText.setCaretVisible (false);
    statusText.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain));
    statusText.setColour (juce::TextEditor::textColourId, LiveRigLookAndFeel::Palette::amber);
    addAndMakeVisible (statusText);

    addAndMakeVisible (inputMeters);
    addAndMakeVisible (outputMeters);
    tabs.setTabBarDepth (30);
    tabs.setOutline (0);
    tabs.addTab ("Channels", juce::Colours::transparentBlack, &channelsPanel, false);
    tabs.addTab ("Outputs", juce::Colours::transparentBlack, &routingPanel, false);
    tabs.addTab ("Recordings", juce::Colours::transparentBlack, &recordingsPanel, false);
    engine.getProcessor().setRecorder (&recorder);
    engine.getProcessor().setPlayback (&soundcheckPlayer);
    addAndMakeVisible (tabs);

    pluginsButton.setTooltip ("Scan and manage installed AU / VST3 plugins");
    pluginsButton.onClick = [this] { catalog.showManagerWindow(); };

    engine.onPrepareProcessing = [this] (double sr, int bs) { rack.setProcessingSpec (sr, bs); };
    rack.onChanged = [this] { channelsPanel.refresh(); recordingsPanel.refreshNames(); };
    channelsPanel.onEdited = [this]
    {
        routingPanel.setMap (engine.getRouting());
        saveSettings();
    };

    typeBox.onChange   = [this] { refreshDevices(); };
    inputBox.onChange  = [this] { refreshCapabilities(); };
    outputBox.onChange = [this] { refreshCapabilities(); };
    rescanButton.onClick = [this]
    {
        engine.rescanDevices (typeBox.getText());
        refreshDevices();
    };
    openButton.onClick  = [this] { openPressed(); };
    driverPanelButton.setTooltip ("Open the audio driver's own settings (ASIO buffer size on Windows).");
    driverPanelButton.onClick = [this]
    {
        if (! engine.showDriverControlPanel())
            uiMessage = "This driver has no settings panel (or no device is running).";
        updateControls();
    };
    closeButton.onClick = [this] { closePressed(); };

    muteButton.onClick = [this]
    {
        engine.setOutputMuted (! engine.isOutputMuted());
        updateControls();
    };

    resetClipsButton.onClick = [this]
    {
        engine.getProcessor().getInputMeters().resetAllClips();
        engine.getProcessor().getOutputMeters().resetAllClips();
    };

    resetPeaksButton.onClick = [this] { engine.resetPerformancePeaks(); };

    autoReconnectToggle.onClick = [this]
    {
        engine.setAutoReconnectSameDevice (autoReconnectToggle.getToggleState());
        saveSettings();
    };

    routingPanel.onMapChanged = [this] (const ChannelMap& map)
    {
        engine.setRouting (map);
        channelsPanel.refresh();
        saveSettings();
    };

    engine.onStateChanged = [this] { updateControls(); };
    engine.startSupervision (250);

    refreshTypes();
    restoreSettings();
    updateControls();

    startTimerHz (4);
    setSize (1280, 820);
}

RecordingsPanel::Host MainComponent::makeRecordingHost()
{
    RecordingsPanel::Host h;
    h.isEngineRunning = [this] { return engine.getStatus().state == EngineState::Running; };
    h.sampleRate = [this] { return engine.getStatus().actualSampleRate; };
    h.numInputs = [this] { return engine.getStatus().numInputs; };
    h.channelName = [this] (int ch) { return rack.getChannelName (ch); };
    h.settingsChanged = [this] { saveSettings(); };
    return h;
}

MainComponent::~MainComponent()
{
    stopTimer();
    recorder.stop();                // closes the WAV files cleanly
    soundcheckPlayer.stop();
    saveSettings();                 // includes plugin states
    engine.onStateChanged = nullptr;
    engine.close();

    // Release plugins (editors first) while the plugin formats still exist.
    channelsPanel.closeAllWindows();
    rack.onChanged = nullptr;
    for (int ch = 0; ch < kMaxChannels; ++ch)
        rack.clearChannel (ch);
    engine.getProcessor().flushWhileStopped();
}

//==============================================================================
void MainComponent::restoreSettings()
{
    juce::String error;
    auto settings = settingsStore.load (error);

    if (! settings)
    {
        engine.setRouting (ChannelMap()); // all outputs silent: no accidental USB feedback loop
        routingPanel.setMap (engine.getRouting());
        uiMessage = "No saved configuration. Select the device, 48000 Hz and a buffer size, then press Open device. "
                    "All outputs start unrouted; see docs/HARDWARE_VALIDATION.md for the QU-32 routing plan.";
        return;
    }

    engine.setRouting (settings->routing);
    routingPanel.setMap (settings->routing);

    const auto& c = settings->engine;
    autoReconnectToggle.setToggleState (c.autoReconnectSameDevice, juce::dontSendNotification);
    startMutedToggle.setToggleState (c.startMuted, juce::dontSendNotification);

    if (engine.getDeviceTypeNames().contains (c.deviceType))
        typeBox.setText (c.deviceType, juce::dontSendNotification);
    refreshDevices();
    selectDevice (inputBox, c.inputDevice);
    selectDevice (outputBox, c.outputDevice);
    refreshCapabilities();
    rateBox.setText (juce::String ((int) c.sampleRate), juce::dontSendNotification);
    bufferBox.setText (juce::String (c.bufferSize), juce::dontSendNotification);

    // Reopen only the exact saved device. If it isn't present, do nothing.
    if (auto r = engine.open (c); r.failed())
        uiMessage = "Saved device was not opened: " + r.getErrorMessage() + ". Nothing else was opened.";
    else
        uiMessage = "Reopened saved device " + juce::String (c.startMuted ? "(outputs muted)." : "(outputs NOT muted).");

    if (! settings->recording.isVoid())
        recordingsPanel.setState (settings->recording);

    // Plugin chains (loaded one after another, asynchronously).
    if (! settings->channels.isVoid())
    {
        juce::Component::SafePointer<MainComponent> safe (this);
        rack.restoreFromVar (settings->channels, [safe] (juce::StringArray errors)
        {
            if (safe == nullptr) return;
            if (! errors.isEmpty())
                safe->uiMessage = "Some plugins were not restored: " + errors.joinIntoString ("; ");
            safe->channelsPanel.refresh();
        });
    }
}

void MainComponent::saveSettings()
{
    auto status = engine.getStatus();
    if (! status.hasConfig)
        return;

    AppSettings s;
    s.engine = status.config;
    s.routing = engine.getRouting();
    s.channels = rack.toVar();
    s.recording = recordingsPanel.getState();

    if (auto r = settingsStore.save (s); r.failed())
        uiMessage = "Could not save settings: " + r.getErrorMessage();
}

//==============================================================================
void MainComponent::refreshTypes()
{
    typeBox.clear (juce::dontSendNotification);
    int id = 1;
    for (auto& t : engine.getDeviceTypeNames())
        typeBox.addItem (t, id++);

    // Preselect the live-grade driver type: ASIO on Windows, CoreAudio on macOS.
    const auto preferred = discovery::preferredDeviceType (engine.getDeviceTypeNames());
    if (preferred.isNotEmpty())
        typeBox.setText (preferred, juce::dontSendNotification);
    else
        typeBox.setSelectedItemIndex (0, juce::dontSendNotification);

    refreshDevices();
}

void MainComponent::refreshDevices()
{
    const auto type = typeBox.getText();
    const auto prevIn = inputBox.getText(), prevOut = outputBox.getText();

    auto fill = [] (juce::ComboBox& box, const juce::StringArray& names)
    {
        box.clear (juce::dontSendNotification);
        box.addItem ("<none>", kNoneId);
        int id = kNoneId + 1;
        for (auto& n : names)
            box.addItem (n, id++);
    };

    fill (inputBox, engine.getDeviceNames (type, true));
    fill (outputBox, engine.getDeviceNames (type, false));

    selectDevice (inputBox, prevIn);
    selectDevice (outputBox, prevOut);
    refreshCapabilities();
}

void MainComponent::selectDevice (juce::ComboBox& box, const juce::String& name)
{
    for (int i = 0; i < box.getNumItems(); ++i)
    {
        if (box.getItemText (i) == name)
        {
            box.setSelectedItemIndex (i, juce::dontSendNotification);
            return;
        }
    }

    // Not present: preselect a Qu-32 if one is connected (UI suggestion only;
    // nothing is opened until the user presses Open device).
    for (int i = 0; i < box.getNumItems(); ++i)
    {
        if (discovery::isLikelyAllenHeathQu (box.getItemText (i)))
        {
            box.setSelectedItemIndex (i, juce::dontSendNotification);
            return;
        }
    }

    box.setSelectedId (kNoneId, juce::dontSendNotification);
}

EngineConfig MainComponent::configFromUi() const
{
    EngineConfig c;
    c.deviceType = typeBox.getText();
    c.inputDevice = inputBox.getSelectedId() == kNoneId ? juce::String() : inputBox.getText();
    c.outputDevice = outputBox.getSelectedId() == kNoneId ? juce::String() : outputBox.getText();
    c.sampleRate = rateBox.getText().getDoubleValue();
    c.bufferSize = bufferBox.getText().getIntValue();
    c.autoReconnectSameDevice = autoReconnectToggle.getToggleState();
    c.startMuted = startMutedToggle.getToggleState();
    return c;
}

void MainComponent::refreshCapabilities()
{
    const auto prevRate = rateBox.getText(), prevBuffer = bufferBox.getText();
    rateBox.clear (juce::dontSendNotification);
    bufferBox.clear (juce::dontSendNotification);

    auto c = configFromUi();
    if (c.inputDevice.isEmpty() && c.outputDevice.isEmpty())
        return;

    juce::String error;
    auto caps = engine.queryCapabilities (c, error);
    if (! caps)
    {
        uiMessage = "Could not read device capabilities: " + error;
        return;
    }

    int id = 1;
    for (auto r : caps->sampleRates)
        rateBox.addItem (juce::String ((int) std::lround (r)), id++);

    id = 1;
    for (int size : kSupportedBufferSizes)
        if (caps->supportsBufferSize (size))
            bufferBox.addItem (juce::String (size), id++);

    // Keep the previous choice if still offered, else suggest 48000 / 64.
    rateBox.setText (prevRate.isNotEmpty() ? prevRate : juce::String ("48000"), juce::dontSendNotification);
    bufferBox.setText (prevBuffer.isNotEmpty() ? prevBuffer : juce::String ("64"), juce::dontSendNotification);

    inputMeters.setNumChannels (caps->numInputs());
    outputMeters.setNumChannels (caps->numOutputs());
    routingPanel.setChannelCounts (caps->numInputs(), caps->numOutputs());
    channelsPanel.setChannelCounts (caps->numInputs(), caps->numOutputs());
}

//==============================================================================
void MainComponent::openPressed()
{
    auto c = configFromUi();
    if (auto r = engine.open (c); r.failed())
    {
        uiMessage = "Open failed: " + r.getErrorMessage();
    }
    else
    {
        uiMessage = "Device opened" + juce::String (engine.isOutputMuted() ? " - outputs MUTED. Press the mute button to pass audio." : ".");
        saveSettings();
    }
    updateControls();
}

void MainComponent::closePressed()
{
    engine.close();
    uiMessage = "Stopped by user.";
    updateControls();
}

void MainComponent::updateControls()
{
    const auto st = engine.getStatus();
    const bool running = st.state == EngineState::Running;

    closeButton.setEnabled (running || st.state == EngineState::DeviceLost);
    driverPanelButton.setEnabled (running && st.hasControlPanel);

    if (running)
    {
        inputMeters.setNumChannels (st.numInputs);
        outputMeters.setNumChannels (st.numOutputs);
        routingPanel.setChannelCounts (st.numInputs, st.numOutputs);
        channelsPanel.setChannelCounts (st.numInputs, st.numOutputs);
        recordingsPanel.setNumChannels (st.numInputs);
    }

    const bool muted = engine.isOutputMuted();
    muteButton.setButtonText (muted ? "OUTPUTS MUTED  (click to pass audio)" : "PASSING AUDIO  (click to mute)");
    muteButton.setColour (juce::TextButton::buttonColourId, muted ? LiveRigLookAndFeel::Palette::dangerRed
                                                                 : LiveRigLookAndFeel::Palette::safeGreen);
    muteButton.setEnabled (true);

    updateStatusText();
}

void MainComponent::timerCallback()
{
    updateStatusText();

    // Plugin parameters change without notifying us: autosave every 60 s.
    if (++autosaveCounter >= 4 * 60)
    {
        autosaveCounter = 0;
        saveSettings();
    }
}

void MainComponent::updateStatusText()
{
    const auto st = engine.getStatus();
    juce::String s;

    s << "ENGINE: " << juce::String (toString (st.state)).toUpperCase();
    if (st.state == EngineState::Running)
        s << "   device '" << st.runningDeviceName << "'   " << juce::String (st.actualSampleRate, 0) << " Hz   buffer "
          << st.actualBufferSize << "   " << st.numInputs << " in / " << st.numOutputs << " out";
    s << "\n";

    s << "QU-32 detected: " << (st.qu32Detected ? "yes (by device name)"
                                : st.allenHeathQuDetected ? "Allen & Heath Qu driver (model not in name)" : "no")
      << "   Outputs: " << (st.outputMuted ? "MUTED" : "passing audio")
      << "   Reconnects: " << st.reconnectCount << "\n";

    if (st.state == EngineState::Running)
    {
        const double sr = st.actualSampleRate > 0 ? st.actualSampleRate : 48000.0;
        s << "Latency (driver-REPORTED, not measured): in " << st.reportedInputLatency << " + out "
          << st.reportedOutputLatency << " = " << st.reportedRoundTripSamples() << " samples ("
          << juce::String (1000.0 * st.reportedRoundTripSamples() / sr, 2) << " ms)\n";

        s << "DSP load (measured, this engine): avg " << juce::String (st.perf.loadAverage * 100.0f, 1)
          << "%  peak " << juce::String (st.perf.loadPeak * 100.0f, 1) << "%   JUCE callback load "
          << juce::String (st.managerCpuUsage * 100.0, 1) << "%\n";

        s << "Dropouts: driver xruns " << (st.deviceXRuns < 0 ? juce::String ("n/a") : juce::String (st.deviceXRuns))
          << "   total (driver + overruns) " << st.managerXRuns
          << "   timing anomalies (heuristic) " << (juce::int64) st.perf.timingAnomalies
          << "   max callback interval " << juce::String (st.perf.maxIntervalMs, 2) << " ms"
          << "   callbacks " << (juce::int64) st.perf.callbacks << "\n";

        s << "Plugins loaded: " << rack.getTotalNumPlugins()
          << " (run inside LiveRig: a crashing plugin stops the app)";
        if (st.chainSkippedBlocks > 0)
            s << "   chains skipped (block too large): " << (juce::int64) st.chainSkippedBlocks;
        s << "\n";

        if (soundcheckPlayer.isPlaying())
            s << "PLAYING RECORDING TO MIXER: " << soundcheckPlayer.getTitle()
              << " (outputs with a recorded track carry the recording, not the live mix)\n";

        if (recorder.isRecording())
            s << "RECORDING " << recorder.getNumTracks() << " tracks  " << juce::String (recorder.getRecordedSeconds(), 0) << " s"
              << (recorder.getDroppedBlocks() > 0 ? "   DROPPED: " + juce::String ((juce::int64) recorder.getDroppedBlocks()) : juce::String())
              << "\n";

        if (st.unauthorisedBlocks > 0)
            s << "Blocks silenced for a device the user did not choose: " << (juce::int64) st.unauthorisedBlocks << "\n";
    }

    if (st.lastError.isNotEmpty())   s << "ERROR: " << st.lastError << "\n";
    if (st.lastWarning.isNotEmpty()) s << "NOTE: " << st.lastWarning << "\n";
    if (uiMessage.isNotEmpty())      s << "> " << uiMessage << "\n";

    if (statusText.getText() != s)
        statusText.setText (s, false);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    LiveRigLookAndFeel::drawBackground (g, getLocalBounds());

    // Glass panels behind the control rows (positions computed in resized()).
    LiveRigLookAndFeel::drawPanel (g, devicePanelArea.toFloat(), 5.0f);
    LiveRigLookAndFeel::drawPanel (g, statusPanelArea.toFloat(), 5.0f, LiveRigLookAndFeel::Palette::amber, 0.6f);

    for (auto* l : { &typeLabel, &inputLabel, &outputLabel, &rateLabel, &bufferLabel })
        LiveRigLookAndFeel::drawEngravedLabel (g, l->getText(), l->getBounds());
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (14);

    // Glass panel 1: device selection + options
    devicePanelArea = area.removeFromTop (112);
    auto panel = devicePanelArea.reduced (14, 10);
    auto labels = panel.removeFromTop (18);
    auto row = panel.removeFromTop (30);
    const int w = (row.getWidth() - 5 * 90 - 20) / 5;

    auto place = [&] (juce::Label& l, juce::Component& c, int width)
    {
        l.setBounds (labels.removeFromLeft (width));
        c.setBounds (row.removeFromLeft (width).reduced (2, 0));
    };
    place (typeLabel, typeBox, w * 2 / 3);
    place (inputLabel, inputBox, w + w / 3);
    place (outputLabel, outputBox, w + w / 3);
    place (rateLabel, rateBox, w * 2 / 3);
    place (bufferLabel, bufferBox, w * 2 / 3);
    rescanButton.setBounds (row.removeFromLeft (90).reduced (2, 0));
    openButton.setBounds (row.removeFromLeft (90).reduced (2, 0));
    closeButton.setBounds (row.removeFromLeft (90).reduced (2, 0));
    driverPanelButton.setBounds (row.removeFromLeft (90).reduced (2, 0));
    pluginsButton.setBounds (row.removeFromLeft (90).reduced (2, 0));

    panel.removeFromTop (8);

    // Row 2: options + mute
    auto row2 = panel.removeFromTop (40);
    autoReconnectToggle.setBounds (row2.removeFromLeft (210));
    startMutedToggle.setBounds (row2.removeFromLeft (120));
    resetPeaksButton.setBounds (row2.removeFromRight (130).reduced (2, 6));
    resetClipsButton.setBounds (row2.removeFromRight (110).reduced (2, 6));
    muteButton.setBounds (row2.removeFromRight (360).reduced (2, 0));

    area.removeFromTop (12);

    // Right: routing. Left: status + meters.
    tabs.setBounds (area.removeFromRight (560));
    area.removeFromRight (12);

    statusPanelArea = area.removeFromTop (136);
    statusText.setBounds (statusPanelArea.reduced (10, 8));
    area.removeFromTop (12);
    inputMeters.setBounds (area.removeFromTop (area.getHeight() / 2).withTrimmedBottom (6));
    outputMeters.setBounds (area.withTrimmedTop (6));
}

} // namespace liverig
