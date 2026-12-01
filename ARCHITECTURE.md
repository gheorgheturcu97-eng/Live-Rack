# LiveRig architecture

This describes what exists now and the boundaries planned for later
modules. Modules marked *planned* have **no code yet**. They will not get
placeholder classes until they are implemented.

## Modules

| Module | Responsibility | Status | Code |
|---|---|---|---|
| A — Audio Engine | device I/O, routing, metering, performance monitoring, device supervision | **Phase 1 implemented** | `src/engine/` |
| B — Plugin Host | AU / VST3 scanning, hosting, state, latency | **Phase 3 core implemented**: per-channel chains, persistence | `src/plugins/`, `src/app/PluginCatalog`, `src/app/ChannelsPanel` |
| C — PA Guard | peak detection, limiter, emergency mute | planned (Phase 5); output mute exists | — |
| D — Broadcast Engine | independent broadcast mix | planned (Phase 7) | — |
| E — Network Audio | Dante / network transport investigation | planned (Phase 8) | — |
| F — Personal Monitor Server | two monitor mixes + transport | planned (Phase 9) | — |
| G — Mobile Monitor Client | web client for phones | planned (Phase 10) | — |
| H — Session Manager | sessions, presets, backup, recovery | **precursor only**: `SettingsStore` (last config + routing) | `src/session/` |
| I — Live Mode | locking, emergency controls | planned (Phase 11); `RoutingPanel::setLocked` exists for it | — |

Executables:

- `LiveRig.app` (`src/app/`): native JUCE GUI, Phase 1 configuration UI.
- `liverig-probe` (`src/probe/`): headless device listing and passthrough runner for hardware validation.
- `liverig-tests` (`tests/`): unit and integration tests.

All three compile the same engine sources (`cmake/LiveRigEngine.cmake`). The engine has no UI dependency.

## Signal flow (Phase 1)

```
Core Audio I/O thread
  AudioDeviceManager ──► AudioEngine::audioDeviceIOCallbackWithContext
                           │  device guard: only the device the user opened is processed,
                           │  anything else gets silence
                           ▼
                         PassthroughProcessor::process
                           1. input meters (pre-processing)
                           2. per input channel: plugin chain (ChainSnapshot) unless empty / channel-bypassed,
                              into preallocated per-channel buffers; else dry (alias-safe copy if needed)
                           3. routing: out[o] = src[map[o]] or silence; mute => silence; every output written
                           4. output meters (post-mute)
                           ▼
                         PerformanceMonitor::recordCallback (DSP load, callback intervals)
```

Plugin chains are an immutable `ChainSnapshot` (shared_ptr<PluginSlot> per
plugin) published through `RtExchange`. The last reference to a removed plugin
is always dropped in `collectGarbage()` on the message thread, never on the
audio thread. Plugins are prepared before publication and re-prepared only
from `AudioEngine::onPrepareProcessing`, which runs while the device is closed.

## Threads and real-time rules

| Thread | Does | Never does |
|---|---|---|
| Core Audio I/O | `process()`, meter capture, perf recording | lock, allocate, free, log, file/network I/O, wait |
| Message (UI) | device open/close, routing edits, settings I/O, supervision `poll()` (4 Hz), meter reading (30 Hz) | — |

Communication:

- **Routing → audio:** `RtExchange<ChannelMap>`. The message thread allocates a
  new immutable snapshot and publishes it with one atomic exchange. The audio
  thread adopts it at the start of the next block. Retired snapshots go into a
  fixed-size single-producer/single-consumer (SPSC) ring and the message thread
  frees them. If the ring is full the audio thread keeps the current snapshot.
  It never blocks and never frees memory.
- **Audio → UI meters:** `MeterBank`. Cache-line-aligned atomics. The audio
  thread accumulates the max peak / mean-square since the last read and the UI
  consumes with `exchange(0)`. Clip flags stay set until reset (sticky).
  NaN/Inf count as clips.
- **Audio → UI stats:** `PerformanceMonitor` atomics.
- **Mute:** one atomic bool.

Verified by tests: no heap operations inside the callback (counted with a
replaced global `operator new/delete`), a 20,000-update concurrent stress test
of `RtExchange`, and a clean ThreadSanitizer run of the whole suite.

## Device handling rules

- `AudioEngine::open()` opens **exactly** the requested type, device, sample
  rate and buffer. Unsupported values are rejected with the supported list.
  The device is never opened at different settings. If the driver comes up at
  other values anyway, it is closed and an error is reported.
- A rejected request leaves an already running device untouched.
- **Device guard.** JUCE's `AudioDeviceManager::audioDeviceListChanged()`
  reopens a *default* device by itself when the current device disappears
  (confirmed in JUCE 9.0.6 source and by the integration test). LiveRig
  authorises the callback only for the device it opened (type + name, checked
  in `audioDeviceAboutToStart`). Other devices receive silence, and `poll()`
  closes them and sets `DeviceLost`. The same mechanism silences the transient
  default device JUCE opens on a device-*type* switch.
- **Auto-reconnect** (optional, default on) reopens the **same** device with
  the same settings when it reappears. It keeps the operator's mute state.
  It never selects a different device.
- Startup restores the saved device only if that exact device is present.

## Latency reporting

The status shows the **driver-reported** input and output latency. In JUCE's
Core Audio backend each figure already includes the buffer size, device
latency, safety offset and stream latency. The sum is labelled
*reported, not measured*. Measured round-trip latency needs a loopback
measurement, which is not implemented yet (next step).

## Configuration and persistence

`AppSettings` (JSON, `schemaVersion` 1) holds `EngineConfig` and `ChannelMap`.
It lives at `~/Library/Application Support/LiveRig/settings.json` on macOS and
is written through a temporary file and replace, on the message thread only.
Indices are 0-based in JSON and 1-based in the UI.

## QU-32 constraint

The QU-32 has no USB insert, and USB returns are fixed to Ch 1-32. So each
processed signal needs a local channel and a separate USB-return channel. See
`docs/HARDWARE_VALIDATION.md`. This caps processed inputs at 16 on a QU-32
and determines the default routing (none) and the "split" preset.

## Planned design notes (not implemented)

- **Plugin hosting (B), next steps:** out-of-process scanning; investigate
  out-of-process hosting for crash isolation (costs latency). Today scanning and
  plugins are in-process; the dead-man's-pedal only prevents a repeat crash
  on the next scan.
- **Parallel processing:** per-channel chains are independent and can be
  spread over worker threads joined to the device's `AudioWorkgroup` (JUCE
  exposes `AudioIODevice::getWorkgroup()` on macOS).
- **PA Guard (C):** on a QU-32, PA processing in the Mac needs LR → USB Out →
  Mac → USB In *n* → Ch *n* → a mix bus → amp outputs. This costs channels
  and depends on the Mac staying up, so the hardware limiter / amp protection
  remains mandatory.
