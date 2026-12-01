#pragma once

#include "DeviceDiscovery.h"
#include "EngineConfig.h"
#include "PassthroughProcessor.h"
#include "PerformanceMonitor.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>

namespace liverig
{

/** Module A: owns the device connection and the real-time callback.

    Threading:
      - All public methods are for the message (control) thread.
      - The device callback runs on the Core Audio I/O thread and only touches
        PassthroughProcessor / PerformanceMonitor / atomics.

    Safety rules implemented here:
      - Opens exactly the device / rate / buffer requested, or fails with a
        reason. No silent fallback.
      - Device guard: JUCE's AudioDeviceManager reopens a *default* device by
        itself when the current one disappears. The engine only processes audio
        for the device the user opened (matched by type + name); any other
        device receives silence and is closed on the next poll(). State becomes
        DeviceLost.
      - Auto-reconnect (optional) only ever reopens the SAME device. */
class AudioEngine : private juce::AudioIODeviceCallback,
                    private juce::ChangeListener,
                    private juce::Timer
{
public:
    struct Status
    {
        EngineState state = EngineState::Stopped;
        EngineConfig config;               ///< last requested configuration
        bool hasConfig = false;

        // Values read back from the running device (0 when not running).
        juce::String runningDeviceName;
        double actualSampleRate = 0.0;
        int actualBufferSize = 0;
        int numInputs = 0;
        int numOutputs = 0;
        int reportedInputLatency = 0;      ///< samples, as reported by the driver (includes buffer)
        int reportedOutputLatency = 0;     ///< samples, as reported by the driver (includes buffer)

        int deviceXRuns = -1;              ///< driver-reported overloads; -1 = not supported
        int managerXRuns = 0;              ///< JUCE AudioDeviceManager total (driver + callback overruns)
        double managerCpuUsage = 0.0;      ///< JUCE's measured callback load (0..1)
        PerformanceMonitor::Snapshot perf; ///< this engine's own measurements

        bool outputMuted = true;
        bool qu32Detected = false;
        bool allenHeathQuDetected = false; ///< broader: includes Windows ASIO driver names
        bool hasControlPanel = false;      ///< running device offers a driver settings panel (ASIO)
        std::uint64_t unauthorisedBlocks = 0; ///< blocks silenced because the device was not the chosen one
        std::uint64_t silencedBlocks = 0;
        std::uint64_t chainSkippedBlocks = 0;
        int reconnectCount = 0;

        juce::String lastError;
        juce::String lastWarning;

        int reportedRoundTripSamples() const noexcept { return reportedInputLatency + reportedOutputLatency; }
    };

    explicit AudioEngine (juce::AudioDeviceManager& manager);
    ~AudioEngine() override;

    //==========================================================================
    // Devices
    juce::StringArray getDeviceTypeNames();
    juce::StringArray getDeviceNames (const juce::String& typeName, bool wantInputs);
    void rescanDevices (const juce::String& typeName);

    /** Capabilities of the devices in config (uses the running device if it is
        the same one). */
    std::optional<DeviceCapabilities> queryCapabilities (const EngineConfig& config, juce::String& error);

    /** Opens exactly what config describes, replacing any open device. */
    juce::Result open (const EngineConfig& config);

    /** Deliberate stop by the user. */
    void close();

    //==========================================================================
    // Processing controls
    void setRouting (const ChannelMap& map);
    const ChannelMap& getRouting() const noexcept { return processor.getRouting(); }

    void setOutputMuted (bool shouldBeMuted) noexcept { processor.setOutputMuted (shouldBeMuted); }
    bool isOutputMuted() const noexcept { return processor.isOutputMuted(); }

    PassthroughProcessor& getProcessor() noexcept { return processor; }

    //==========================================================================
    // Monitoring
    Status getStatus() const;
    std::optional<DeviceCapabilities> getRunningCapabilities() const { return runningCaps; }

    /** Housekeeping + device supervision. Called by the internal timer once
        startSupervision() has been called; tests call it directly. */
    void poll();

    void startSupervision (int intervalMs = 250) { startTimer (intervalMs); }
    void stopSupervision() { stopTimer(); }

    /** Opens the driver's own settings window (ASIO drivers on Windows set the
        buffer size there). Returns false if the running device has none.
        If the driver changes rate or buffer, the status reports it. */
    bool showDriverControlPanel();

    /** Resets the measured DSP-load peak and max callback interval. */
    void resetPerformancePeaks() noexcept { perf.resetPeaks(); }

    /** Applies immediately (also stored in the config used for reconnects). */
    void setAutoReconnectSameDevice (bool shouldReconnect) noexcept { config.autoReconnectSameDevice = shouldReconnect; }

    /** Minimum time between automatic reconnect attempts. */
    void setReconnectIntervalMs (int ms) noexcept { reconnectIntervalMs = ms; }

    /** Called on the message thread while the device is CLOSED, just before a
        device is opened with this sample rate and buffer size. Hosted
        plugins are (re)prepared here, when the audio thread can't use them. */
    std::function<void (double sampleRate, int bufferSize)> onPrepareProcessing;

    /** Called on the message thread after state changes. */
    std::function<void()> onStateChanged;

private:
    // AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceError (const juce::String& errorMessage) override;

    void changeListenerCallback (juce::ChangeBroadcaster*) override { poll(); }
    void timerCallback() override { poll(); }

    juce::Result openInternal (const EngineConfig& config, bool isReconnect);
    void closeDeviceInternal();
    bool configuredDevicesPresent();
    void setState (EngineState newState);
    juce::Result fail (const juce::String& message);

    juce::AudioDeviceManager& dm;
    PassthroughProcessor processor;
    PerformanceMonitor perf;

    EngineConfig config;
    bool hasConfig = false;
    EngineState state = EngineState::Stopped;
    juce::String lastError, lastWarning;
    std::optional<DeviceCapabilities> runningCaps;
    int reconnectCount = 0;
    int reconnectIntervalMs = 2000;
    juce::uint32 lastReconnectAttemptMs = 0;

    // Device guard
    std::atomic<bool> openingInProgress { false };
    std::atomic<bool> callbackAuthorised { false };
    std::atomic<std::uint64_t> unauthorisedBlocks { 0 };
    mutable std::mutex authMutex;
    juce::String authorisedType, authorisedName;
    juce::String pendingDeviceError;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

} // namespace liverig
