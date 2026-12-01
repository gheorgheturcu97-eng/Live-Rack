#pragma once

#include "ChannelsPanel.h"
#include "MeterBankComponent.h"
#include "PluginCatalog.h"
#include "RecordingsPanel.h"
#include "RoutingPanel.h"

#include "engine/AudioEngine.h"
#include "session/SettingsStore.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace liverig
{

/** Phase 1 main window: device configuration, engine status, input/output
    meters, output routing and the output mute. */
class MainComponent final : public juce::Component, private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    void restoreSettings();
    void saveSettings();

    void refreshTypes();
    void refreshDevices();
    void refreshCapabilities();
    void selectDevice (juce::ComboBox& box, const juce::String& name);
    EngineConfig configFromUi() const;

    void openPressed();
    void closePressed();
    void updateControls();
    void updateStatusText();

    // Order matters: the engine must be destroyed before the device manager.
    juce::AudioDeviceManager deviceManager;
    MultitrackRecorder recorder;   // declared before the engine: outlives the audio callback
    TakeStreamer soundcheckPlayer; // idem
    AudioEngine engine { deviceManager };
    SettingsStore settingsStore { SettingsStore::defaultLocation() };
    PluginCatalog catalog;
    ChannelFxRack rack { engine.getProcessor(), catalog.makeFactory() };

    juce::Label typeLabel { {}, "Driver" }, inputLabel { {}, "Input device" }, outputLabel { {}, "Output device" },
                rateLabel { {}, "Sample rate" }, bufferLabel { {}, "Buffer (samples)" };
    juce::ComboBox typeBox, inputBox, outputBox, rateBox, bufferBox;
    juce::TextButton rescanButton { "Rescan" }, openButton { "Open device" }, closeButton { "Stop" },
                     driverPanelButton { "Driver panel" }, pluginsButton { "Plugins" };
    juce::ToggleButton autoReconnectToggle { "Auto-reconnect same device" }, startMutedToggle { "Start muted" };

    juce::TextButton muteButton;
    juce::TextButton resetClipsButton { "Reset clips" }, resetPeaksButton { "Reset load peaks" };

    juce::TextEditor statusText;

    MeterBankComponent inputMeters  { engine.getProcessor().getInputMeters(),  "INPUTS (from device)" };
    MeterBankComponent outputMeters { engine.getProcessor().getOutputMeters(), "OUTPUTS (to device, post-mute)" };
    RoutingPanel routingPanel;
    ChannelsPanel channelsPanel { engine, rack, catalog };
    RecordingsPanel recordingsPanel { recorder, soundcheckPlayer, makeRecordingHost() };
    RecordingsPanel::Host makeRecordingHost();
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    int autosaveCounter = 0;

    juce::Rectangle<int> devicePanelArea, statusPanelArea;

    juce::String uiMessage; // last message from a user action (e.g. why open failed)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace liverig
