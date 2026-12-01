# Development status

**Current phase: 3 (plugin hosting) started at the user's request, after the
Phase 1 input path was confirmed on the Mac.** Phase 1 items still open are
listed below; Phase 2 (multichannel features) is partly covered by the
Channels tab (names, bypass, routing).

## Phase 3 — plugin hosting (2026-12-01)

Implemented:
- `ChannelFxRack` (Module B control side): per-input-channel chains, add (async), insert, remove, reorder, per-plugin bypass, channel bypass, names, latency sum, JSON persistence of descriptions + plugin state, sequential restore with error report for missing plugins.
- Real-time path: chains published as immutable snapshots (same `RtExchange` as routing); plugins prepared before publication; re-prepared only while the device is closed (`AudioEngine::onPrepareProcessing`); destroyed only on the message thread. Mono hosting, stereo-only plugins fed dual-mono and averaged.
- App: Channels tab, chain editor window, plugin editor windows (generic editor fallback), plugin manager with explicit Scan buttons and dead-man's-pedal blacklist, autosave.
- Tests: 15 new test groups with in-memory test plugins (see TESTING.md).

Virtual soundcheck (2026-12-01): `src/recording/TakeStreamer` plays a take back to the device
outputs, track recorded from input n -> output n (on the QU-32: set those channels' source to USB).
Background thread reads WAVs into lock-free FIFOs; the audio thread only pulls; a block with any
track short of data is silence + counted as a gap (tracks never drift). Outputs with a track carry
the recording instead of the live mix; mute still silences all. Recordings tab: "Play to mixer (USB)",
position bar (seek), status. Blocked while recording and vice versa.
User's first real recording on the Mac: 2 h 14 min, 32 tracks, no dropped blocks shown (photo).

Multitrack recording (2026-12-01): `src/recording/MultitrackRecorder` — one mono 24-bit WAV per
armed channel, dry or after-plugins tap, written by a background thread through lock-free FIFOs
(ThreadedWriter); a slow disk drops + counts blocks, never stalls audio. Takes in
~/Music/LiveRig Recordings/<date time>/ with take.json. RECORDINGS tab: REC/STOP, arm channels,
takes list. Take mixer window: waveforms, fader/pan/mute/solo per track, playback on a separate
monitoring device (Allen & Heath devices excluded, never touches the live engine), Export mix
(stereo 24-bit WAV), fader settings saved in take.json. UI restyled to vintage hardware (no glass).
Not yet: punch-in, markers, recording levels in the tab, playback while recording the same take.

Mix buses + channel levels (2026-12-01): routing is now output <- SUM of inputs (64-bit source
mask per output). "Send to" adds a channel to an output's mix, so e.g. all vocals -> Out 31 and
all instruments -> Out 32 are summed in LiveRig. Per-channel Level (-60..+12 dB, off) applied after
the plugin chain, ramped over one block on change; persisted. No bus processing / bus faders yet;
summed outputs can exceed 0 dBFS (watch the output clip lamps).

Built-in vocal effects (`src/plugins/BuiltinPlugins`, format "LiveRig", always available, also on Windows):
LR Gate, LR Voice EQ (24 dB/oct HPF + low shelf + presence peak + air shelf), LR De-Esser
(dynamic band reduction), LR Compressor (soft knee, stereo-linked), LR Reverb (juce::Reverb).
Original DSP, RBJ biquads computed in place, no allocation in processBlock (tested). Generic
parameter windows (no custom editors yet), no gain-reduction meters yet.

Not yet done / limits:
- **No real third-party AU/VST3 plugin has been loaded yet.** Compatibility unknown until tested on the Mac with the plugins actually used.
- No crash isolation: plugins are in-process.
- No latency compensation between channels (each processed channel is independent; reported latency shown).
- No per-plugin CPU measurement; overall engine DSP load includes plugins.
- No presets / chain copy-paste yet (Phase 4).
Software side implemented and tested on Linux. **macOS build and QU-32
hardware validation pending.** Phase 1 is *not* complete until those pass.
Phase 2 must not start before then.

## Development environment used (2026-12-01)

| Item | Found |
|---|---|
| OS | Ubuntu 24.04.5 LTS, x86_64 cloud VM (**not macOS**) |
| Compilers | GCC 13.3, Clang 18.1 |
| Build | CMake 3.28.3, Ninja |
| Xcode / macOS SDK | **not available** |
| JUCE | 9.0.6 (latest tag, 2026-11-19), cloned from GitHub |
| Audio devices | **none** (no `/dev/snd`, no ALSA cards) |
| QU-32 | **not available** |
| Git | project not under version control yet |

## Platform status (updated 2026-12-01)

| Platform | Status |
|---|---|
| macOS arm64 (Mac mini M4 Pro) | **Built and run by the user.** "QU-32 Audio" running at 48000 / 64: input signal confirmed, 0 dropouts in a short run, reported latency 3.83 ms (see HARDWARE_VALIDATION log). The user's copy was still the Phase 1 build at that time. Output path, stability and measured latency not yet tested. |
| Windows x64 | ASIO + WASAPI, A&H Qu ASIO driver-name detection, "Driver panel" button, driver-side buffer/rate change warning, MSVC static runtime. **Builds with MSVC and all automated tests pass on GitHub Actions (windows-latest).** Not yet run on a Windows PC with the QU-32. Attempted MinGW cross-compile: rejected by JUCE (`MinGW is not supported`), so the Windows build needs MSVC (local VS 2022 or GitHub Actions). |
| Linux x86_64 (dev VM) | builds, all tests pass (522 assertions) |

## Implemented (Phase 0 + Phase 1 software)

- Project structure, CMake build (arm64-only, macOS 15 deployment target on Apple; JUCE from `external/JUCE` or FetchContent)
- **Module A, Audio Engine** (`src/engine/`):
  - `AudioEngine`: device enumeration, capability query, exact-config open, close, supervision, device guard, same-device auto-reconnect, status
  - `PassthroughProcessor`: real-time routing, mute, alias-safe, input/output metering
  - `RtExchange`: lock-free snapshot hand-off to the audio thread
  - `MeterBank`, `MeterMath`: lock-free level capture, dB and ballistics
  - `PerformanceMonitor`: measured DSP load, callback intervals, timing anomalies
  - `ChannelMap`, `EngineConfig`, `DeviceDiscovery` (QU-32 name detection)
- **Module H precursor** (`src/session/SettingsStore`): last config + routing, JSON, temp-file-and-replace writes
- **GUI app** (`src/app/`): device/rate/buffer selection, Open/Stop, mute, auto-reconnect and start-muted options, status panel, 2 × meter banks, routing panel (1:1, QU-32 split, clear, per-output source)
- **liverig-probe**: device listing, headless passthrough run with per-second stats
- **Tests**: 48 test groups / 508 assertions (unit + virtual-device integration), ThreadSanitizer clean
- Docs: README, ARCHITECTURE, TESTING, docs/HARDWARE_VALIDATION

## Build status

| Platform | Status |
|---|---|
| Linux x86_64, GCC 13, Debug + Release (LTO) | ✅ builds (app, probe, tests) |
| macOS 15 arm64, Apple Clang / Xcode | ⏳ **not attempted** (no Mac available) |

## Testing results

See TESTING.md. Summary: 508/508 assertions pass in Debug and Release; 20/20
repeated integration runs pass; ThreadSanitizer reports no races. **No
hardware tests have been performed.**

## Key findings this phase

1. **JUCE silently reopens a default device** when the current one
   disappears (`AudioDeviceManager::audioDeviceListChanged`). Without a guard,
   audio could go to the Mac's speakers or another interface mid-service.
   LiveRig's guard silences and closes such devices. Test-verified.
2. **The QU-32 cannot return processed audio to the same channel.** It has no
   USB insert, and USB returns are fixed 1:1 to Ch 1-32, so each processed
   input costs two channels. **Max 16 processed inputs on a QU-32.** The
   project goal "return up to 32 processed channels" is not achievable with
   this mixer alone. Options: accept ≤16 processed channels; add a second
   interface or a stagebox and a mixer with USB inserts (e.g. A&H SQ, which
   supports USB insert send/return); or use a different return path.
   **This needs a decision from you before Phase 2.**
3. **USB feedback-loop hazard** with naive 1:1 routing (see HARDWARE_VALIDATION §1).
   Defaults changed: all outputs unrouted, outputs muted on open.

## Known issues / limitations

- Nothing verified on macOS. Compile errors specific to Apple Clang or the macOS SDK are possible but unlikely (only portable JUCE/C++20 is used).
- The exact Core Audio name of the QU-32 is unconfirmed; detection uses a pattern.
- Latency shown is **driver-reported only**. No measured round-trip latency yet.
- "Timing anomalies" is a heuristic, not a dropout count. Driver xruns come from `getXRunCount()`, whose support on the QU-32's Core Audio driver is unverified.
- No App Nap / power-management handling yet (macOS may throttle the UI when the app is in the background; the Core Audio I/O thread is not throttled).
- Device guard identifies devices by type + name. Two identical devices with the same name could not be told apart.
- Meters are read by one consumer (the UI). A second reader would split the readings.
- JUCE licence (AGPLv3 or commercial) not yet chosen.
- Linux builds print a JUCE MIDI assertion on machines without `/dev/snd/seq`. This is harmless and Linux-only.

## Remaining work for Phase 1

1. Build on the Mac mini (README) and fix any macOS-specific compile issues.
2. Run the hardware procedure (docs/HARDWARE_VALIDATION.md §4.1–4.9, 4.11) and record results.
3. Implement measured round-trip latency (step 4.10, below), then measure.
4. Update `isLikelyQu32` if the real device name differs.

## Windows-specific open points

- Confirm the A&H ASIO driver name and that it exposes 32 in / 32 out at 48 kHz.
- ASIO buffer sizes are usually chosen in the driver panel; LiveRig only
  accepts sizes the driver reports. Verify which sizes the Qu driver offers.
- Only one application can usually use an ASIO driver at a time. Close other audio software.
- Windows power plan "High performance", USB selective suspend off: to be documented after testing.

## Exact next development step

**Add loopback latency measurement to `liverig-probe`:**
`liverig-probe latency --device NAME --out N --in M`. It emits a short
impulse on output N and detects it on input M (with a cable or QU-32 routing
from USB return N to USB send M). It reports measured round-trip samples/ms
next to the driver-reported figure. Pure detection logic will get unit tests;
the measurement itself only means something on the hardware. After that, run
the hardware validation on the Mac and close Phase 1.
