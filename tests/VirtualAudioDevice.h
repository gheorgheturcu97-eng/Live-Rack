#pragma once

// TEST-ONLY virtual audio device.
//
// Drives the real AudioDeviceManager -> AudioEngine -> PassthroughProcessor
// path from its own thread, like a driver would. It generates a known DC
// value per input channel ((ch + 1) / 128) and records what the engine wrote
// to each output, so tests can verify routing end to end. Devices can be
// "unplugged" and "re-plugged" to exercise the device-loss guard.
//
// It is not part of the application and does not stand in for real-hardware
// validation.

#include "engine/EngineTypes.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <thread>

namespace liverig::test
{

inline float inputDcValue (int channel) noexcept { return (float) (channel + 1) / 128.0f; }

struct VirtualDeviceSpec
{
    juce::String name;
    int numInputs = 32;
    int numOutputs = 32;
    juce::Array<double> sampleRates { 44100.0, 48000.0 };
    juce::Array<int> bufferSizes { 32, 64, 128, 256, 512 };
    int defaultBufferSize = 256;
    int inputLatency = 10;  // reported, samples (excluding buffer)
    int outputLatency = 12; // reported, samples (excluding buffer)
};

/** What a virtual device observed. Shared between device thread and tests. */
struct DeviceObservations
{
    std::atomic<std::uint64_t> callbacks { 0 };
    std::atomic<std::uint64_t> nonZeroOutputBlocks { 0 };
    std::atomic<bool> inconsistentBlock { false };  // output not constant within a block
    std::atomic<long> allocationsInCallback { 0 };  // heap ops inside the engine callback
    std::array<std::atomic<float>, kMaxChannels> lastOutput {};

    void reset()
    {
        callbacks = 0;
        nonZeroOutputBlocks = 0;
        inconsistentBlock = false;
        allocationsInCallback = 0;
        for (auto& v : lastOutput) v = 0.0f;
    }
};

class VirtualDeviceType;

class VirtualDevice final : public juce::AudioIODevice
{
public:
    VirtualDevice (const VirtualDeviceSpec& spec,
                   std::shared_ptr<DeviceObservations> obs,
                   std::shared_ptr<std::atomic<bool>> present);
    ~VirtualDevice() override;

    juce::StringArray getOutputChannelNames() override;
    juce::StringArray getInputChannelNames() override;
    juce::Array<double> getAvailableSampleRates() override { return spec.sampleRates; }
    juce::Array<int> getAvailableBufferSizes() override { return spec.bufferSizes; }
    int getDefaultBufferSize() override { return spec.defaultBufferSize; }

    juce::String open (const juce::BigInteger& inputChannels, const juce::BigInteger& outputChannels,
                       double sampleRate, int bufferSizeSamples) override;
    void close() override;
    bool isOpen() override { return opened; }
    void start (juce::AudioIODeviceCallback* callback) override;
    void stop() override;
    bool isPlaying() override { return playing.load() && present->load(); }
    juce::String getLastError() override { return lastError; }
    int getCurrentBufferSizeSamples() override { return bufferSize; }
    double getCurrentSampleRate() override { return sampleRate; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return activeOutputs; }
    juce::BigInteger getActiveInputChannels() const override { return activeInputs; }
    int getOutputLatencyInSamples() override { return spec.outputLatency + bufferSize; }
    int getInputLatencyInSamples() override { return spec.inputLatency + bufferSize; }
    int getXRunCount() const noexcept override { return 0; }

private:
    void run();

    VirtualDeviceSpec spec;
    std::shared_ptr<DeviceObservations> obs;
    std::shared_ptr<std::atomic<bool>> present;

    bool opened = false;
    std::atomic<bool> playing { false };
    juce::String lastError;
    double sampleRate = 48000.0;
    int bufferSize = 256;
    juce::BigInteger activeInputs, activeOutputs;

    juce::AudioBuffer<float> inBuffer, outBuffer;
    std::vector<const float*> inPtrs;
    std::vector<float*> outPtrs;

    juce::AudioIODeviceCallback* callback = nullptr;
    std::thread thread;
};

class VirtualDeviceType final : public juce::AudioIODeviceType
{
public:
    VirtualDeviceType() : juce::AudioIODeviceType ("Virtual") {}

    /** Plugs a device in (or back in). Notifies listeners. */
    void plug (const VirtualDeviceSpec& spec);

    /** Unplugs: its stream stops immediately, then listeners are notified. */
    void unplug (const juce::String& name);

    std::shared_ptr<DeviceObservations> observations (const juce::String& name);

    void scanForDevices() override {}
    juce::StringArray getDeviceNames (bool wantInputNames) const override;
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* device, bool asInput) const override;
    bool hasSeparateInputsAndOutputs() const override { return false; }
    juce::AudioIODevice* createDevice (const juce::String& outputDeviceName,
                                       const juce::String& inputDeviceName) override;

private:
    struct Entry
    {
        VirtualDeviceSpec spec;
        std::shared_ptr<DeviceObservations> obs = std::make_shared<DeviceObservations>();
        std::shared_ptr<std::atomic<bool>> present = std::make_shared<std::atomic<bool>> (false);
    };

    juce::StringArray order;               // plug order: index 0 is the "default"
    std::map<juce::String, Entry> entries; // includes unplugged devices (present == false)
};

} // namespace liverig::test
