#include "AudioEngine.h"

#include <cmath>

namespace liverig
{

AudioEngine::AudioEngine (juce::AudioDeviceManager& manager)
    : dm (manager)
{
    processor.prepare (kDefaultMaxBlockSize);
    dm.addAudioCallback (this);
    dm.addChangeListener (this);
}

AudioEngine::~AudioEngine()
{
    stopTimer();
    dm.removeChangeListener (this);
    dm.removeAudioCallback (this); // after this the audio thread can't reach us
    closeDeviceInternal();
}

//==============================================================================
juce::StringArray AudioEngine::getDeviceTypeNames()
{
    juce::StringArray names;
    for (auto* t : dm.getAvailableDeviceTypes())
        names.add (t->getTypeName());
    return names;
}

juce::StringArray AudioEngine::getDeviceNames (const juce::String& typeName, bool wantInputs)
{
    if (auto* t = discovery::findType (dm, typeName))
        return t->getDeviceNames (wantInputs);
    return {};
}

void AudioEngine::rescanDevices (const juce::String& typeName)
{
    if (auto* t = discovery::findType (dm, typeName))
        t->scanForDevices();
}

std::optional<DeviceCapabilities> AudioEngine::queryCapabilities (const EngineConfig& c, juce::String& error)
{
    if (state == EngineState::Running && runningCaps.has_value() && hasConfig
        && c.deviceType == config.deviceType && c.inputDevice == config.inputDevice
        && c.outputDevice == config.outputDevice)
        return runningCaps;

    auto* type = discovery::findType (dm, c.deviceType);
    if (type == nullptr)
    {
        error = "Device type '" + c.deviceType + "' is not available";
        return std::nullopt;
    }

    return discovery::query (*type, c.inputDevice, c.outputDevice, error);
}

//==============================================================================
juce::Result AudioEngine::open (const EngineConfig& newConfig)
{
    return openInternal (newConfig, false);
}

juce::Result AudioEngine::fail (const juce::String& message)
{
    lastError = message;
    setState (EngineState::Error);
    return juce::Result::fail (message);
}

juce::Result AudioEngine::openInternal (const EngineConfig& newConfig, bool isReconnect)
{
    JUCE_ASSERT_MESSAGE_THREAD

    // --- Pre-flight checks. A rejected request leaves a running device alone.
    auto reject = [this] (const juce::String& message)
    {
        lastError = message;
        if (state != EngineState::Running)
            setState (EngineState::Error);
        else if (onStateChanged)
            onStateChanged();
        return juce::Result::fail (message);
    };

    if (auto r = newConfig.validate(); r.failed())
        return reject (r.getErrorMessage());

    auto* type = discovery::findType (dm, newConfig.deviceType);
    if (type == nullptr)
        return reject ("Device type '" + newConfig.deviceType + "' is not available on this system");

    type->scanForDevices();

    if (newConfig.inputDevice.isNotEmpty() && ! type->getDeviceNames (true).contains (newConfig.inputDevice))
        return reject ("Input device '" + newConfig.inputDevice + "' was not found");

    if (newConfig.outputDevice.isNotEmpty() && ! type->getDeviceNames (false).contains (newConfig.outputDevice))
        return reject ("Output device '" + newConfig.outputDevice + "' was not found");

    juce::String error;
    auto caps = queryCapabilities (newConfig, error); // uses cached caps if it's the running device
    if (! caps)
        return reject (error);

    caps->typeName = newConfig.deviceType;
    caps->inputDevice = newConfig.inputDevice;
    caps->outputDevice = newConfig.outputDevice;

    if (! caps->supportsSampleRate (newConfig.sampleRate))
    {
        juce::StringArray rates;
        for (auto r : caps->sampleRates) rates.add (juce::String ((int) std::lround (r)));
        return reject ("Device does not support " + juce::String ((int) newConfig.sampleRate)
                       + " Hz (supported: " + rates.joinIntoString (", ") + ")");
    }

    if (! caps->supportsBufferSize (newConfig.bufferSize))
    {
        juce::StringArray sizes;
        for (auto s : caps->bufferSizes) sizes.add (juce::String (s));
        return reject ("Device does not support a " + juce::String (newConfig.bufferSize)
                       + "-sample buffer (supported: " + sizes.joinIntoString (", ") + ")");
    }

    // --- Commit: from here on the previous device is replaced.
    config = newConfig;
    hasConfig = true;

    const bool previousMute = processor.isOutputMuted();
    closeDeviceInternal();

    if (onPrepareProcessing)
        onPrepareProcessing (newConfig.sampleRate, newConfig.bufferSize);

    // Normally a no-op (macOS has only "CoreAudio"). If the type changes JUCE
    // opens that type's default device; the guard keeps it silent until our
    // own setup replaces it.
    if (dm.getCurrentAudioDeviceType() != newConfig.deviceType)
        dm.setCurrentAudioDeviceType (newConfig.deviceType, true);

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    setup.inputDeviceName = newConfig.inputDevice;
    setup.outputDeviceName = newConfig.outputDevice;
    setup.sampleRate = newConfig.sampleRate;
    setup.bufferSize = newConfig.bufferSize;
    setup.useDefaultInputChannels = false;
    setup.useDefaultOutputChannels = false;
    setup.inputChannels.setRange (0, caps->numInputs(), true);
    setup.outputChannels.setRange (0, caps->numOutputs(), true);

    perf.prepare (newConfig.sampleRate);
    processor.getInputMeters().resetAllClips();
    processor.getOutputMeters().resetAllClips();

    // Explicit open: start muted if configured. Reconnect: keep the operator's
    // last mute choice.
    processor.setOutputMuted (isReconnect ? previousMute : newConfig.startMuted);

    openingInProgress = true;
    const auto setupError = dm.setAudioDeviceSetup (setup, true);
    openingInProgress = false;

    auto* device = dm.getCurrentAudioDevice();

    if (setupError.isNotEmpty() || device == nullptr)
    {
        closeDeviceInternal();
        return fail ("Could not open device: " + (setupError.isNotEmpty() ? setupError : juce::String ("unknown error")));
    }

    const double actualRate = device->getCurrentSampleRate();
    const int actualBuffer = device->getCurrentBufferSizeSamples();

    if (std::abs (actualRate - newConfig.sampleRate) > 0.5 || actualBuffer != newConfig.bufferSize)
    {
        closeDeviceInternal();
        return fail ("Device opened at " + juce::String (actualRate) + " Hz / " + juce::String (actualBuffer)
                     + " samples instead of the requested " + juce::String (newConfig.sampleRate) + " Hz / "
                     + juce::String (newConfig.bufferSize) + ". Closed it rather than run with different settings.");
    }

    {
        std::lock_guard<std::mutex> lock (authMutex);
        authorisedType = device->getTypeName();
        authorisedName = device->getName();
    }
    callbackAuthorised = true;

    runningCaps = caps;

    juce::StringArray warnings = processor.getRouting().validateAgainst (caps->numInputs(), caps->numOutputs());
    if (! device->isPlaying())
        warnings.add ("Device opened but is not streaming");

    lastWarning = warnings.joinIntoString ("; ");
    lastError.clear();

    if (isReconnect)
        ++reconnectCount;

    setState (EngineState::Running);
    return juce::Result::ok();
}

void AudioEngine::closeDeviceInternal()
{
    callbackAuthorised = false;
    dm.closeAudioDevice();
    runningCaps.reset();
}

void AudioEngine::close()
{
    JUCE_ASSERT_MESSAGE_THREAD
    closeDeviceInternal();
    {
        std::lock_guard<std::mutex> lock (authMutex);
        authorisedName.clear();
        authorisedType.clear();
    }
    lastError.clear();
    lastWarning.clear();
    setState (EngineState::Stopped);
}

void AudioEngine::setRouting (const ChannelMap& map)
{
    processor.setRouting (map);

    if (runningCaps)
        lastWarning = map.validateAgainst (runningCaps->numInputs(), runningCaps->numOutputs()).joinIntoString ("; ");

    if (onStateChanged)
        onStateChanged();
}

void AudioEngine::setState (EngineState newState)
{
    state = newState;

    if (onStateChanged)
        onStateChanged();
}

//==============================================================================
bool AudioEngine::configuredDevicesPresent()
{
    auto* type = discovery::findType (dm, config.deviceType);
    if (type == nullptr)
        return false;

    type->scanForDevices();

    return (config.inputDevice.isEmpty()  || type->getDeviceNames (true).contains (config.inputDevice))
        && (config.outputDevice.isEmpty() || type->getDeviceNames (false).contains (config.outputDevice));
}

void AudioEngine::poll()
{
    JUCE_ASSERT_MESSAGE_THREAD

    processor.collectGarbage();

    {
        std::lock_guard<std::mutex> lock (authMutex);
        if (pendingDeviceError.isNotEmpty())
        {
            lastError = "Device error: " + pendingDeviceError;
            pendingDeviceError.clear();
        }
    }

    auto* device = dm.getCurrentAudioDevice();

    if (state == EngineState::Running)
    {
        juce::String expectedName;
        {
            std::lock_guard<std::mutex> lock (authMutex);
            expectedName = authorisedName;
        }

        const bool healthy = device != nullptr
                          && callbackAuthorised.load()
                          && device->getName() == expectedName
                          && device->isPlaying();

        if (! healthy)
        {
            const auto otherDevice = (device != nullptr && device->getName() != expectedName) ? device->getName() : juce::String();

            closeDeviceInternal();

            lastError = "Lost device '" + expectedName + "' at "
                      + juce::Time::getCurrentTime().toString (false, true, true, true)
                      + ". Engine stopped; it will not switch to another device.";

            if (otherDevice.isNotEmpty())
                lastError << " (The system tried to open '" << otherDevice << "'; it was kept silent and closed.)";

            if (config.autoReconnectSameDevice)
                lastError << " Waiting for '" << expectedName << "' to return.";

            lastReconnectAttemptMs = juce::Time::getMillisecondCounter();
            setState (EngineState::DeviceLost);
            return;
        }

        // Drivers (notably ASIO, after a reset request or a change in their own
        // control panel) can restart at a different rate/buffer. Never hide it.
        const double rate = device->getCurrentSampleRate();
        const int buffer = device->getCurrentBufferSizeSamples();
        const bool drifted = std::abs (rate - config.sampleRate) > 0.5 || buffer != config.bufferSize;
        const auto driftText = "Driver is now running at " + juce::String ((int) rate) + " Hz / " + juce::String (buffer)
                             + " samples (requested " + juce::String ((int) config.sampleRate) + " / "
                             + juce::String (config.bufferSize) + "). Changed outside LiveRig.";

        if (drifted && ! lastWarning.contains (driftText))
        {
            lastWarning = driftText;
            perf.prepare (rate);
            if (onStateChanged) onStateChanged();
        }
        else if (! drifted && lastWarning.startsWith ("Driver is now running at"))
        {
            lastWarning.clear();
            if (onStateChanged) onStateChanged();
        }
        return;
    }

    // Not running: nothing should be open. If the OS/JUCE opened a device on
    // its own, close it.
    if (device != nullptr)
        closeDeviceInternal();

    if (state == EngineState::DeviceLost && hasConfig && config.autoReconnectSameDevice)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastReconnectAttemptMs < (juce::uint32) reconnectIntervalMs)
            return;

        lastReconnectAttemptMs = now;

        if (configuredDevicesPresent())
        {
            const auto savedError = lastError;
            if (openInternal (config, true).failed())
            {
                // Stay in DeviceLost (not Error) so we keep waiting for the same device.
                lastError = savedError + " Reconnect attempt failed: " + lastError;
                setState (EngineState::DeviceLost);
            }
            else
            {
                lastWarning = "Reconnected to '" + config.outputDevice + "' at "
                            + juce::Time::getCurrentTime().toString (false, true, true, true)
                            + (lastWarning.isNotEmpty() ? "; " + lastWarning : juce::String());
            }
        }
    }
}

bool AudioEngine::showDriverControlPanel()
{
    JUCE_ASSERT_MESSAGE_THREAD

    auto* device = dm.getCurrentAudioDevice();
    if (state != EngineState::Running || device == nullptr || ! device->hasControlPanel())
        return false;

    device->showControlPanel(); // modal; the driver may restart itself afterwards
    poll();                     // report any rate/buffer change immediately
    return true;
}

AudioEngine::Status AudioEngine::getStatus() const
{
    Status s;
    s.state = state;
    s.config = config;
    s.hasConfig = hasConfig;
    s.lastError = lastError;
    s.lastWarning = lastWarning;
    s.outputMuted = processor.isOutputMuted();
    s.unauthorisedBlocks = unauthorisedBlocks.load();
    s.silencedBlocks = processor.getSilencedBlockCount();
    s.chainSkippedBlocks = processor.getChainSkippedBlockCount();
    s.reconnectCount = reconnectCount;
    s.perf = perf.getSnapshot();
    s.qu32Detected = discovery::isLikelyQu32 (config.inputDevice) || discovery::isLikelyQu32 (config.outputDevice);
    s.allenHeathQuDetected = discovery::isLikelyAllenHeathQu (config.inputDevice)
                          || discovery::isLikelyAllenHeathQu (config.outputDevice);

    if (state == EngineState::Running)
    {
        if (auto* device = dm.getCurrentAudioDevice())
        {
            s.runningDeviceName = device->getName();
            s.actualSampleRate = device->getCurrentSampleRate();
            s.actualBufferSize = device->getCurrentBufferSizeSamples();
            s.numInputs = device->getActiveInputChannels().countNumberOfSetBits();
            s.numOutputs = device->getActiveOutputChannels().countNumberOfSetBits();
            s.reportedInputLatency = device->getInputLatencyInSamples();
            s.reportedOutputLatency = device->getOutputLatencyInSamples();
            s.deviceXRuns = device->getXRunCount();
            s.managerXRuns = dm.getXRunCount();
            s.managerCpuUsage = dm.getCpuUsage();
            s.hasControlPanel = device->hasControlPanel();
        }
    }

    return s;
}

//==============================================================================
// Audio thread

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                                    float* const* outputChannelData, int numOutputChannels,
                                                    int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    const auto startNs = PerformanceMonitor::nowNs();

    if (! callbackAuthorised.load (std::memory_order_acquire))
    {
        for (int ch = 0; ch < numOutputChannels; ++ch)
            if (outputChannelData[ch] != nullptr)
                juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);

        unauthorisedBlocks.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    processor.process (inputChannelData, numInputChannels, outputChannelData, numOutputChannels, numSamples);

    perf.recordCallback (startNs, PerformanceMonitor::nowNs(), numSamples);
}

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    bool ok = openingInProgress.load();

    if (! ok && device != nullptr)
    {
        std::lock_guard<std::mutex> lock (authMutex);
        ok = authorisedName.isNotEmpty()
          && device->getName() == authorisedName
          && device->getTypeName() == authorisedType;
    }

    callbackAuthorised.store (ok, std::memory_order_release);
}

void AudioEngine::audioDeviceStopped()
{
}

void AudioEngine::audioDeviceError (const juce::String& errorMessage)
{
    std::lock_guard<std::mutex> lock (authMutex);
    pendingDeviceError = errorMessage;
}

} // namespace liverig
