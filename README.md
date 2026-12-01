# LiveRig

A native real-time multichannel audio processing platform for live sound
(church services, rehearsals, streaming), for an **Allen & Heath QU-32**
connected over USB to either a **Mac (Apple Silicon, Core Audio)** or a
**Windows 10/11 PC (x64, ASIO)**.

C++20 · JUCE 9.0.6 · Core Audio / ASIO / WASAPI · CMake. Not a DAW.

> **Current state: Phase 1, the audio engine foundation.** It builds and
> passes its automated tests on Linux. It has **not yet been built or run on
> macOS, and has not been tested with a QU-32.** See DEVELOPMENT.md for
> exactly what is done and what is pending.

## Phase 1 features

- Device selection (driver type, input device, output device) with QU-32 name detection
- Sample rate and buffer selection (32 / 64 / 128 / 256 / 512 / 1024). Only exact values are accepted; there is no silent fallback.
- Real-time passthrough with per-output routing (output ← any input, or silent)
- Output mute, on by default whenever a device is opened
- Input meters (pre-routing) and output meters (post-mute) with peak hold and sticky clip lamps
- Engine status: state, device, actual rate and buffer, channel counts, driver-reported latency, measured DSP load, driver xruns, callback timing anomalies
- Device guard: never switches to another device. If the chosen device disappears it stops, and it can reconnect to the **same** device.
- Last configuration and routing saved and restored
- `liverig-probe`: headless device listing and passthrough runs for hardware testing

## Plugins per channel (Phase 3, started)

- **Channels** tab: for every input channel: name, **FX** (plugin chain), **BYP** (bypass processing, dry signal passes), **Send to** (device output).
- **FX** opens the channel's chain: *+ Add plugin*, *Edit* (plugin window), *BYP* per plugin, reorder (▲▼), remove (✕), *Clear chain*. Shows the reported plugin latency.
- **Plugins** button: plugin manager. Press *Scan AudioUnit* / *Scan VST3* once after installing plugins.
- Chains, plugin settings and channel names are saved (on every edit, every 60 s, and at quit) and restored at start.
- Plugins are hosted mono (or stereo with the outputs averaged to mono if a plugin has no mono mode). Instruments are refused.
- Plugins run **inside** LiveRig: a plugin that crashes takes LiveRig down. Keep the mixer's "DIRECT / NO MAC" scene ready.

## Platforms

| | macOS | Windows |
|---|---|---|
| CPU | Apple Silicon (arm64) | x64 |
| OS | macOS 15+ | Windows 10/11 64-bit |
| Driver for QU-32 | none (Core Audio class-compliant) | **Allen & Heath Qu USB ASIO driver** (download from allen-heath.com, Qu product page → Software) |
| Driver type in LiveRig | CoreAudio | **ASIO** (preselected). "Windows Audio" (WASAPI) also available but has higher latency. DirectSound is disabled. |
| Buffer size | set in LiveRig | usually set in the **ASIO driver panel** ("Driver panel" button). LiveRig warns if the driver runs at a different size. |
| Compiler | Xcode 16+ (Apple Clang) | **Visual Studio 2022** (MSVC). MinGW is not supported by JUCE. |

Status: macOS app built and run on the target Mac mini; QU-32 seen as
"QU-32 Audio" and input signal confirmed by the user. Windows: **builds and
passes the automated tests with MSVC on GitHub Actions**; not yet run on a
Windows PC with the QU-32.

## Requirements

- macOS 15+ on Apple Silicon (arm64 only, no Rosetta)
- Xcode 16+ command line tools (Apple Clang with C++20), CMake ≥ 3.22, Ninja (optional), Git
- JUCE 9.0.6. Fetched automatically, or point `-DLIVERIG_JUCE_DIR` at a checkout.
- JUCE licence: JUCE 9 modules are dual-licensed **AGPLv3 / commercial JUCE licence**. Choose one before distributing builds.

## Build (macOS)

```bash
git clone <this repo> LiveRig && cd LiveRig
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release     # fetches JUCE 9.0.6 if external/JUCE is absent
cmake --build build
ctest --test-dir build --output-on-failure
```

Xcode project instead: `cmake -S . -B build-xcode -G Xcode`.

## Build (Windows)

Install **Visual Studio 2022 or newer, Community edition** (free) with the *Desktop development
with C++* workload (includes CMake), and **Git**. Then in the *Developer
PowerShell for VS 2022*:

```powershell
git clone <this repo> LiveRig; cd LiveRig
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Outputs: `build\src\app\LiveRig_artefacts\Release\LiveRig.exe` and
`build\src\probe\liverig_probe_artefacts\Release\liverig-probe.exe`.
The C++ runtime is linked statically, so the .exe can be copied to another PC.

Or let GitHub build it: pushing the repo runs `.github/workflows/build.yml`,
which builds and tests on Windows and macOS and offers `LiveRig-windows-x64`
for download under the run's *Artifacts*.

Licences: JUCE 9 (AGPLv3 or commercial) and the Steinberg ASIO SDK headers
bundled in JUCE (GPLv3). Fine for internal church use; check obligations
before distributing builds to others.

Outputs:

- `build/src/app/LiveRig_artefacts/Release/LiveRig.app`
- `build/src/probe/liverig_probe_artefacts/Release/liverig-probe`
- `build/tests/liverig_tests_artefacts/Release/liverig-tests`

The app asks for **microphone permission** on first launch. Core Audio input
needs it. Without it, inputs are silent.

## Hardware setup

Read **docs/HARDWARE_VALIDATION.md** before connecting anything to a PA. Key points:

- The QU-32 has **no USB insert**. A processed signal must come back on a
  *different* channel (USB returns are fixed to Ch 1-32). At most 16 inputs
  can be processed.
- Wrong routing can create a **digital feedback loop** through USB. LiveRig
  starts with all outputs unrouted and muted.
- Keep a "DIRECT / NO MAC" scene on the mixer as the real fallback.

## Basic use

1. Connect the QU-32 by USB, then launch LiveRig.
2. Choose driver *CoreAudio*, the QU-32 as input and output device, 48000 Hz, 64 samples. Press **Open device**.
3. Check the input meters and the status box.
4. Route outputs (for the QU-32 use **1-16>17-32**), then press the red **OUTPUTS MUTED** button to pass audio.

Headless check: `liverig-probe list`, then `liverig-probe run --device "<name>" --buffer 64 --seconds 30`.

## Documentation

- DEVELOPMENT.md: status, results, known issues, next steps
- ARCHITECTURE.md: modules, threads, real-time design
- TESTING.md: test plan and results
- docs/HARDWARE_VALIDATION.md: QU-32 facts, routing plan, hardware test procedure
