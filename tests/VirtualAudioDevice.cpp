#include "VirtualAudioDevice.h"
#include "AllocationTracker.h"

#include <chrono>
#include <utility>

namespace liverig::test
{

VirtualDevice::VirtualDevice (const VirtualDeviceSpec& s,
                              std::shared_ptr<DeviceObservations> o,
                              std::shared_ptr<std::atomic<bool>> p)
    : juce::AudioIODevice (s.name, "Virtual"), spec (s), obs (std::move (o)), present (std::move (p))
{
}

VirtualDevice::~VirtualDevice() { close(); }

juce::StringArray VirtualDevice::getOutputChannelNames()
{
    juce::StringArray names;
    for (int i = 0; i < spec.numOutputs; ++i) names.add ("Out " + juce::String (i + 1));
    return names;
}

juce::StringArray VirtualDevice::getInputChannelNames()
{
    juce::StringArray names;
    for (int i = 0; i < spec.numInputs; ++i) names.add ("In " + juce::String (i + 1));
    return names;
}

juce::String VirtualDevice::open (const juce::BigInteger& inputChannels, const juce::BigInteger& outputChannels,
                                  double newSampleRate, int newBufferSize)
{
    close();

    if (! present->load())
        return lastError = "Device is not connected";

    if (! spec.sampleRates.contains (newSampleRate))
        return lastError = "Unsupported sample rate";

    if (newBufferSize <= 0)
        newBufferSize = spec.defaultBufferSize;

    if (! spec.bufferSizes.contains (newBufferSize))
        return lastError = "Unsupported buffer size";

    sampleRate = newSampleRate;
    bufferSize = newBufferSize;

    activeInputs = inputChannels;
    activeInputs.setRange (spec.numInputs, juce::jmax (0, activeInputs.getHighestBit() + 1 - spec.numInputs), false);
    activeOutputs = outputChannels;
    activeOutputs.setRange (spec.numOutputs, juce::jmax (0, activeOutputs.getHighestBit() + 1 - spec.numOutputs), false);

    const int numIn = activeInputs.countNumberOfSetBits();
    const int numOut = activeOutputs.countNumberOfSetBits();

    inBuffer.setSize (juce::jmax (1, numIn), bufferSize);
    outBuffer.setSize (juce::jmax (1, numOut), bufferSize);
    inPtrs.clear();
    outPtrs.clear();

    // JUCE passes only active channels, compacted, in ascending order.
    int k = 0;
    for (int ch = 0; ch < spec.numInputs; ++ch)
    {
        if (! activeInputs[ch]) continue;
        juce::FloatVectorOperations::fill (inBuffer.getWritePointer (k), inputDcValue (ch), bufferSize);
        inPtrs.push_back (inBuffer.getReadPointer (k));
        ++k;
    }

    for (int i = 0; i < numOut; ++i)
        outPtrs.push_back (outBuffer.getWritePointer (i));

    opened = true;
    lastError.clear();
    return {};
}

void VirtualDevice::close()
{
    stop();
    opened = false;
}

void VirtualDevice::start (juce::AudioIODeviceCallback* cb)
{
    if (! opened || cb == nullptr || playing)
        return;

    callback = cb;
    callback->audioDeviceAboutToStart (this);
    playing = true;
    thread = std::thread ([this] { run(); });
}

void VirtualDevice::stop()
{
    if (thread.joinable())
    {
        playing = false;
        thread.join();
    }

    playing = false;

    if (auto* cb = std::exchange (callback, nullptr))
        cb->audioDeviceStopped();
}

void VirtualDevice::run()
{
    const auto period = std::chrono::microseconds ((long long) (1.0e6 * bufferSize / sampleRate));
    auto next = std::chrono::steady_clock::now();
    const juce::AudioIODeviceCallbackContext context;

    while (playing.load() && present->load())
    {
        // Simulate stale driver memory: the engine must overwrite every output.
        for (auto* p : outPtrs)
            juce::FloatVectorOperations::fill (p, 0.123f, bufferSize);

        long heapOps = 0;
        {
            ScopedAllocationCounter counter;
            callback->audioDeviceIOCallbackWithContext (inPtrs.data(), (int) inPtrs.size(),
                                                        outPtrs.data(), (int) outPtrs.size(),
                                                        bufferSize, context);
            heapOps = counter.count();
        }
        obs->allocationsInCallback += heapOps;

        bool nonZero = false;
        for (size_t i = 0; i < outPtrs.size(); ++i)
        {
            const float* p = outPtrs[i];
            const float first = p[0];
            for (int n = 1; n < bufferSize; ++n)
                if (p[n] != first) obs->inconsistentBlock = true;

            nonZero |= first != 0.0f;
            if (i < (size_t) kMaxChannels)
                obs->lastOutput[i] = first;
        }

        if (nonZero) ++obs->nonZeroOutputBlocks;
        ++obs->callbacks;

        next += period;
        std::this_thread::sleep_until (next);
    }
}

//==============================================================================
void VirtualDeviceType::plug (const VirtualDeviceSpec& spec)
{
    auto& e = entries[spec.name];
    e.spec = spec;
    e.present->store (true);
    order.addIfNotAlreadyThere (spec.name);
    callDeviceChangeListeners();
}

void VirtualDeviceType::unplug (const juce::String& name)
{
    auto it = entries.find (name);
    if (it == entries.end()) return;

    it->second.present->store (false); // stream thread exits on next cycle
    callDeviceChangeListeners();
}

std::shared_ptr<DeviceObservations> VirtualDeviceType::observations (const juce::String& name)
{
    auto it = entries.find (name);
    return it != entries.end() ? it->second.obs : nullptr;
}

juce::StringArray VirtualDeviceType::getDeviceNames (bool) const
{
    juce::StringArray names;
    for (auto& n : order)
        if (auto it = entries.find (n); it != entries.end() && it->second.present->load())
            names.add (n);
    return names;
}

int VirtualDeviceType::getIndexOfDevice (juce::AudioIODevice* device, bool asInput) const
{
    return device != nullptr ? getDeviceNames (asInput).indexOf (device->getName()) : -1;
}

juce::AudioIODevice* VirtualDeviceType::createDevice (const juce::String& outputDeviceName,
                                                      const juce::String& inputDeviceName)
{
    const auto name = outputDeviceName.isNotEmpty() ? outputDeviceName : inputDeviceName;
    auto it = entries.find (name);

    if (it == entries.end() || ! it->second.present->load())
        return nullptr;

    return new VirtualDevice (it->second.spec, it->second.obs, it->second.present);
}

} // namespace liverig::test
