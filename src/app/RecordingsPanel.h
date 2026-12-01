#pragma once

#include "recording/MultitrackRecorder.h"
#include "recording/TakeStreamer.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace liverig
{

/** RECORDINGS tab: arm channels, REC / STOP, the list of takes, and opening a
    take in the mixer window. */
class RecordingsPanel final : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    struct Host
    {
        std::function<bool()> isEngineRunning;
        std::function<double()> sampleRate;
        std::function<int()> numInputs;
        std::function<juce::String (int)> channelName; ///< "" if unnamed
        std::function<void()> settingsChanged;
    };

    RecordingsPanel (MultitrackRecorder& recorder, TakeStreamer& player, Host host);
    ~RecordingsPanel() override;

    void setNumChannels (int numInputs);
    void refreshNames();
    void refreshTakes();

    juce::var getState() const;              ///< armed channels + tap, for settings
    void setState (const juce::var& state);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // ListBoxModel
    int getNumRows() override { return takes.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { openMixer (row); }

    void timerCallback() override;
    void toggleRecording();
    void openMixer (int row);
    void togglePlayToMixer();
    void rebuildArmButtons();
    juce::String labelFor (int channel) const;

    MultitrackRecorder& recorder;
    TakeStreamer& player;
    Host host;
    int numChannels = 32;
    std::array<bool, kMaxChannels> armed {};

    juce::TextButton recButton { "REC" }, armNamedButton { "Arm named" }, armAllButton { "Arm all" }, armNoneButton { "Clear" },
                     openButton { "Open mixer" }, folderButton { "Show files" }, refreshButton { "Refresh" },
                     playButton { "Play to mixer (USB)" };
    juce::Slider playPosition { juce::Slider::LinearBar, juce::Slider::NoTextBox };
    juce::Label playLabel;
    juce::ComboBox tapBox;
    juce::Label timeLabel, statusLabel;
    juce::OwnedArray<juce::TextButton> armButtons;
    juce::Component armHolder;
    juce::Viewport armViewport;
    juce::ListBox takeList { "Takes", this };
    juce::Array<TakeInfo> takes;
    juce::String lastError;
    juce::Rectangle<int> armCaption, takesCaption;
};

} // namespace liverig
