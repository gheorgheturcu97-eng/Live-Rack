# CLAUDE.md — LiveRig (Live-Rack)

Instructions for Claude Code working in this repository. Read this first, then
`DEVELOPMENT.md` (current status), `ARCHITECTURE.md`, `TESTING.md` and
`docs/HARDWARE_VALIDATION.md`.

## The user

- Church sound operator, **not a software developer**. Communicate in **Romanian**,
  plainly. Give exact Terminal / PowerShell commands to copy-paste.
- Hardware: **Mac mini M4 Pro** (primary dev + test machine) and a **Windows x64 PC**,
  **Allen & Heath QU-32** over USB. The user can test on the real hardware and send photos.
- Ask before anything that touches the live PA. Remind them to keep the PA muted/low on first tests.

## What this is

Native real-time multichannel audio processing app for live sound (worship services,
rehearsals, streaming): QU-32 USB in → per-channel plugin chains → back to the QU-32.
**Not a DAW. Not a prototype. Not a mockup.** C++20, JUCE 9.0.6, CMake.
macOS: Core Audio, AU + VST3, arm64 only. Windows: ASIO (+ WASAPI), VST3, MSVC only (JUCE rejects MinGW).

## Priorities (in order)

1. Functional audio processing 2. Real-time stability 3. Safe audio architecture
4. Low latency 5. Reliable routing 6. Correct plugin hosting 7. Buildability
8. Automated tests 9. Hardware validation 10. UI.
The UI never takes priority over audio. Code + verification are the deliverables, not plans.

## Commands

macOS (from the repo root):
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release   # first time (fetches JUCE 9.0.6 if external/JUCE absent)
cmake --build build
ctest --test-dir build --output-on-failure
./build/tests/liverig_tests_artefacts/Release/liverig_tests [Engine|Session|Integration]   # verbose
./build/src/probe/liverig_probe_artefacts/Release/liverig-probe list
open build/src/app/LiveRig_artefacts/Release/LiveRig.app
```
Windows (Developer PowerShell, Visual Studio 2022+):
```powershell
cmake -S . -B build -A x64; cmake --build build --config Release; ctest --test-dir build -C Release --output-on-failure
```
CI: `.github/workflows/build.yml` builds + tests Windows (MSVC) and macOS on every push and uploads
`LiveRig-windows-x64` as an artifact. Windows MSVC build + tests are green as of 2026-12-01.

**After every change: build, run all tests, fix failures before moving on.** Never skip this.

## Code map

```
src/engine/    Module A, audio engine (no GUI deps)
  AudioEngine          device open/close, device guard, same-device reconnect, status, onPrepareProcessing hook
  PassthroughProcessor RT path: input meters -> per-channel plugin chain -> channel level (ramped) -> mix/routing -> mute -> output meters
  RtExchange           lock-free snapshot hand-off control -> audio thread (retired objects freed on message thread)
  ChannelMap           output <- SUM of inputs (source bitmask per output); sendInputTo() adds to a mix
  ChannelChains        PluginSlot / ChainSnapshot
  MeterBank, MeterMath, PerformanceMonitor, EngineConfig, DeviceDiscovery
src/plugins/   Module B control side: ChannelFxRack (chains, bypass, names, persistence, async restore);
               BuiltinPlugins: LiveRig's own vocal effects (Gate, Voice EQ, De-Esser, Compressor, Reverb)
src/recording/ MultitrackRecorder (RT-safe per-channel WAV recording, TakeInfo), TakeMixer (mix math, export),
               TakeStreamer (virtual soundcheck: take -> device outputs via lock-free FIFOs)
src/session/   SettingsStore (JSON, schemaVersion 1; temp file + replace) — precursor of Module H
src/app/       JUCE GUI: MainComponent, ChannelsPanel (Channels tab + chain editor + plugin windows),
               RoutingPanel (Outputs tab), RecordingsPanel (Recordings tab), TakeMixerWindow (waveforms,
               faders, monitoring playback, export), MeterBankComponent, PluginCatalog, LiveRigLookAndFeel (vintage style)
src/probe/     liverig-probe CLI (device listing, headless passthrough run)
tests/         JUCE UnitTest: CoreTests, PluginTests (in-memory test plugins), EngineIntegrationTests
               (test-only VirtualAudioDevice driving the real AudioDeviceManager), AllocationTracker
```
Engine sources are compiled into each executable via `liverig_add_engine()` (cmake/LiveRigEngine.cmake).
New engine/plugin/session `.cpp` files must be added to `LIVERIG_ENGINE_SOURCES` there.

## Real-time rules (audio callback / `process()`)

Never on the audio thread: file or disk I/O, network, plugin scanning/loading, JSON, UI, locks/mutexes,
heap allocation or deallocation, blocking logging, anything with unbounded time.
- State to the audio thread only through `RtExchange` snapshots, atomics, or preallocated buffers.
- Plugins: configure + `prepareToPlay` **before** publishing; re-prepare only in
  `AudioEngine::onPrepareProcessing` (device closed); last reference released on the message thread.
- Every output buffer is fully written every block (copy or clear).
- Tests enforce this: `ScopedAllocationCounter` must report 0 heap ops in `process()` / the device callback.
  Add the same check to any new RT code.

## Safety rules (from the project directive — do not weaken)

- Never silently switch audio devices, change routing, sample rate or buffer size. Open exactly what was
  requested or fail with a reason. JUCE's AudioDeviceManager reopens a *default* device on its own when the
  current one disappears — the device guard in AudioEngine must stay (tested).
- Never silently modify processing during a service; never auto-remove plugins.
- New installs: every output unrouted; outputs muted on open (configurable).
- Never fabricate measurements (latency, CPU, xruns) or hardware tests. Label values as
  *reported*, *estimated* or *measured*. Never claim a hardware test that the user didn't perform.
- Never claim guaranteed PA protection or fail-safe operation. Software bypass ≠ hardware bypass.
- Plugins run in-process: no crash isolation. Don't claim otherwise.
- No arbitrary limits on plugin counts. No non-functional buttons, fake meters or simulated processing.
- Secondary systems (network, monitors, recording) must never be able to stall the audio engine.

## QU-32 facts (confirmed by A&H docs/forums; device name confirmed on the Mac)

- macOS Core Audio name: **"QU-32 Audio"**, 32 in / 32 out, 48 kHz. Windows: A&H Qu USB ASIO driver
  (name to be confirmed; `isLikelyAllenHeathQu` matches it).
- **No USB insert on Qu.** A channel's source is either local preamp or USB, not both. USB returns are
  hard-mapped 1:1 to Ch 1-32. So a processed signal needs a *different* return channel
  (e.g. mic on Ch 1 → USB Out 1 → LiveRig → Out 17 → Ch 17 sourced from USB). **Max 16 processed inputs.**
- Routing input *n* to output *n* can create a **digital feedback loop** if Ch *n* is sourced from USB.
  The UI flags this in red; the "1-16>17-32" preset avoids it.
- Fallback: mixer scenes "LIVERIG" and "DIRECT / NO MAC" (docs/HARDWARE_VALIDATION.md).
- macOS lets several apps share the QU-32 (e.g. Ableton records while LiveRig processes); ASIO on Windows is
  usually exclusive.

## Current status (2026-12-01)

- Phase 1 engine done and tested; on the Mac the user built/ran the app and **confirmed input signal**.
  Still open: output path test, buffer sweep 32/64/128/256 on hardware, 1-hour stability run,
  device unplug test, **measured** round-trip latency (tool not written yet).
- Phase 3 plugin hosting core done: Channels tab (name / FX / BYP / Send to), chain editor, plugin windows,
  plugin manager with Scan buttons, persistence + autosave. **No real AU/VST3 plugin tested yet.**
- Windows: builds + tests pass on CI; not yet run on the Windows PC with the QU-32.
- Built-in vocal effects (format "LiveRig") added; listed first in "+ Add plugin". Not yet heard on real voices.
- Mac hardware: "QU-32 Audio" at 48000/64 running, input confirmed, reported latency 3.83 ms, 0 dropouts (short run).
- Recording + take mixer + vintage UI added (2026-12-01). User recorded 2 h 14 min / 32 tracks on the Mac.
  Engine peak DSP load 68 % seen once during that run: investigate.
- Virtual soundcheck playback ("Play to mixer (USB)") added; not yet tried on the QU-32. The user wants a vintage look (no glass).
- 719 test assertions, all passing; ThreadSanitizer clean (as of Phase 1).

## Next steps (agree with the user before starting a large one)

1. Help the user validate real plugins on the Mac (Apple AUNBandEQ / AUDynamicsProcessor first, then their own).
   Fix whatever real plugins expose (bus layouts, editors, state restore, latency).
2. Multitrack recording: DONE (dry / after-plugins, Recordings tab, take mixer, export). Validate on the Mac
   with the QU-32 (a real service length recording, check dropped blocks). Ideas: markers, rec level meters.
3. Loopback latency measurement in `liverig-probe` (impulse out N → detect in M), report as *measured*.
4. Phase 4 channel rack extras: chain copy/paste/duplicate, chain presets, groups, per-channel meters.
5. Phase 5 PA Guard, 6 sessions, 7 broadcast, 8 network/Dante investigation, 9-10 personal monitors,
   11 LIVE MODE, 12 fail-safe — see the original directive order. One phase at a time,
   each built, tested and documented before the next.

## Working conventions

- Small, incremental changes; keep modules independent with clear interfaces; no monolith.
- Every feature gets tests (unit and, where possible, virtual-device integration). Real-plugin and
  hardware behaviour must be confirmed by the user and recorded in TESTING.md / HARDWARE_VALIDATION.md.
- Update `DEVELOPMENT.md` (status, known issues, next step) and `TESTING.md` (what ran, what passed,
  what was NOT tested) with every milestone. Be honest about what remains.
- Report to the user concisely: what was implemented, build status, tests run/passed/failed,
  hardware validation status, known problems, the exact next step.
- Commit with clear messages; push to `origin main` (GitHub: gheorgheturcu97-eng/Live-Rack) so CI builds Windows.
