#pragma once

#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

namespace liverig::builtin
{

/** LiveRig's own effects ("LiveRig" plugin format): Voice EQ, Compressor,
    De-Esser, Gate, Reverb. Original DSP, no third-party code.

    Real-time: processBlock() never allocates; filter coefficients are
    computed in place (RBJ biquads) when a parameter changes. Mono or stereo
    (each channel processed; dynamics are stereo-linked). No custom editors:
    LiveRig shows JUCE's generic parameter editor. */

inline constexpr const char* kFormatName = "LiveRig";

/** Descriptions of all built-in effects, for the "Add plugin" menu. */
juce::Array<juce::PluginDescription> descriptions();

/** Creates a built-in effect by name ("LR Voice EQ", ...); nullptr if unknown. */
std::unique_ptr<juce::AudioPluginInstance> create (const juce::String& name);

} // namespace liverig::builtin
