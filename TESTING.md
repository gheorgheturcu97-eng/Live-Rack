# Testing

## Environment of the recorded results

All results below come from **one environment only**:

- Ubuntu 24.04, x86_64 cloud VM, 2 cores, **no audio hardware** (no `/dev/snd`)
- GCC 13.3, CMake 3.28, Ninja, JUCE 9.0.6
- Date: 2026-12-01

**Not tested anywhere yet: macOS, Core Audio, Apple Silicon, Xcode/Apple
Clang, the QU-32, any real audio device.** The DSP-load figures below come
from a virtual device on a VM. They say nothing about the Mac's performance.

## How to run

```bash
ctest --test-dir build --output-on-failure      # registered tests
./build/tests/liverig_tests_artefacts/<Config>/liverig_tests             # everything, verbose
./build/tests/liverig_tests_artefacts/<Config>/liverig_tests Engine      # one category
```

Categories: `Engine` (unit), `Session` (unit), `Integration`.

## Test inventory

### Unit tests (`tests/CoreTests.cpp`)

| Area | What is verified |
|---|---|
| ChannelMap | default silent; identity; QU-32 split layout (no output fed by same-numbered input); range checks leave map unchanged; validation against device channel counts; JSON round trip; malformed JSON rejected |
| RtExchange | newest snapshot adopted; unconsumed snapshot freed; **acquire() does no heap operations**; full retire ring defers instead of blocking; **20,000-update two-thread stress test**: no torn snapshots, no leaks (live-object count back to 0) |
| MeterBank / MeterMath | block peak and RMS; sine RMS = peak/√2; max held until consumed; sticky clip at 24-bit full scale; NaN/Inf flagged as clip; invalid channel/buffer ignored; **capture() does no heap operations**; dB conversion; ballistics (attack, fall, hold, hold expiry) |
| PerformanceMonitor | load = processing time / period; timing anomaly only beyond 1.5 periods; peak/reset; **no heap operations** |
| PassthroughProcessor | starts muted; **bit-exact 32-channel identity passthrough at 32/64/128/256 samples**; custom routing and fan-out; unrouted outputs cleared (stale driver data overwritten); out-of-range routes silent; routing change effective next block; mute; aliased in/out buffers handled (swap stays correct); oversize aliased block → silence + counter; null pointers / zero sizes; **process() incl. routing adoption does no heap operations** |
| Config & Settings | validation; JSON round trip; settings file save/load; corrupt JSON, wrong schemaVersion and missing file rejected; new settings default to all outputs silent |
| DeviceDiscovery | Qu-32 name matching (accepts "Qu-32", "QU 32", "Qu-32 Audio"…; rejects Qu-16/24/SB/Pac, "Qu-320") |

Heap operations are counted by replacing global `operator new/delete` in the
test binary (`tests/AllocationTracker.cpp`), per thread.

### Plugin-chain tests (`tests/PluginTests.cpp`)

In-memory **test** plugins (gain/offset, stereo-only, instrument, latency).
Verified: input-centric routing (`sendInputTo`); a plugin affects only its
channel; processed channel sent to another output; chain order and reordering;
live plugin and channel bypass; removal restores dry; stereo-only plugins
(dual-mono in, averaged out); mono preferred; instruments rejected; prepared
before insertion and re-prepared on spec change; latency sum; **no heap
operations in LiveRig code with 16 plugins active**; oversize blocks pass dry
and are counted; persistence round trip through JSON (names, bypass, order,
plugin state) with a missing plugin reported; on a streaming virtual device:
processed channel 1 arrives on output 17, 20× add/remove churn while
streaming, re-prepare on reopen at 128 samples, every plugin freed, **none
destroyed off the message thread**.

**Not covered:** any real AU / VST3 plugin.

### Built-in effect tests (`tests/BuiltinPluginTests.cpp`)

Measured on synthetic sines at 48 kHz: EQ flat by default, HPF at 120 Hz attenuates 40 Hz by > 30 dB,
1 kHz unaffected, +6 dB presence at 3 kHz; compressor unity below threshold, 12 ± 1.5 dB reduction
for 16 dB over threshold at 4:1, makeup; de-esser −12 dB at its centre with 12 dB range, 500 Hz
unchanged, transparent when not triggered; gate open above threshold, −Range below; reverb tail
after an impulse; state round trip; full 5-effect chain in the rack: 0 heap operations over 200 blocks.
UI path checked under Xvfb: LiveRig menu lists the 5 effects, adding works, parameter window opens.

### Recording tests (`tests/RecordingTests.cpp`)

1 s of 4-channel audio through the processor on a separate thread with 2 channels armed:
0 heap ops on the audio thread, WAV per channel (mono, 24-bit, exact length), samples identical
within 24-bit precision, take.json correct; processed vs dry tap; refuses without armed channels /
sample rate / when already recording; full FIFO drops and counts instead of blocking; 25
start/stop cycles while another thread captures continuously (no crash, 25 takes); pan law,
fader, mute/solo, mix settings JSON; export mix renders the expected stereo values.
UI checked under Xvfb: Recordings tab, take list, mixer window with waveforms, Export mix
produced a stereo 24-bit WAV. **Not tested on the Mac / with the QU-32 yet.**

### Integration tests (`tests/EngineIntegrationTests.cpp`)

These use the real `juce::AudioDeviceManager` and `AudioEngine` with a
**test-only** virtual device type (`tests/VirtualAudioDevice.*`). It streams
from its own thread at real-time pace, feeds a distinct DC level per input,
records outputs, pre-fills outputs with stale data, and counts heap
operations inside the callback. It can be unplugged and replugged.

| Test | Verified |
|---|---|
| enumeration | types, devices, capabilities (32 in / 32 out, buffer list) |
| 48 kHz × {32, 64, 128, 256} | opens at exactly that size; 32×32 passthrough end-to-end, every output = its input; every sample written; **0 heap operations in callback while streaming**; meters read the right levels; callbacks counted; reported latency passed through |
| live routing + mute | routing change and fan-out while streaming; unrouted outputs silent; mute/unmute |
| startMuted | explicit open → outputs silent |
| unsupported buffer / rate | rejected with supported list; **running device left untouched** |
| missing device / unknown type | Error state, nothing opened |
| **device lost** | JUCE opened its default device by itself (confirmed in log); the guard kept it **silent**; engine closed it and entered DeviceLost; with auto-reconnect off, a replug does nothing |
| auto-reconnect | reopens only the same device with the same settings and keeps the operator's mute state; nothing opened while the device is absent |
| device-type switch | JUCE's transient default device kept silent |
| destruction while streaming | clean shutdown |

**Mutation check:** with the device guard deliberately disabled, the
device-lost test failed. So the test does detect the hazard it is meant to
catch. (The first version of the test missed it because the fallback device
had no inputs. That was fixed.)

## Results (2026-12-01, Linux VM)

| Run | Result |
|---|---|
| Debug build (GCC 13), all targets incl. GUI app | builds, 0 errors |
| Release build (GCC 13, `-O3 -flto`), all targets | builds, 0 errors; no warnings from project sources |
| `ctest` Debug | 3/3 passed |
| `ctest` Release | 3/3 passed |
| Full suite, Release | 508 assertions passed, 0 failed, 48 test groups (Phase 1) |
| Full suite after Windows + plugin work | **585 assertions passed, 0 failed, 65 test groups**, 5 consecutive runs |
| After recording + vintage UI | **719 assertions passed, 0 failed, 82 test groups** |
| After built-in effects | **634 assertions passed, 0 failed, 73 test groups** |
| **Windows x64, MSVC, GitHub Actions** | configure + build + ctest **passed** (run on commit c5e8309; packaging step then fixed) |
| Integration repeated 20× (Release) | 20/20 passed |
| Full suite under **ThreadSanitizer** (GCC, Debug) | 508 passed, **0 TSan warnings** |
| `liverig-probe list` | runs; reports ALSA with no devices (VM has no audio hardware) |
| `liverig-probe run --device Qu-32` | correctly fails "Input device 'Qu-32' was not found", exit code 2, nothing else opened |
| GUI app under Xvfb | launches, renders, no crash; screenshot `docs/screenshot-linux-vm.png`. No device available, so meters show nothing. |

Observed on the virtual device (VM, **not meaningful for the Mac**): engine
DSP load for 32×32 passthrough averaged roughly 0.4-2 % of the buffer period.

## Not performed

- Automated tests on macOS (the user built and ran the app; ctest results on the Mac not yet reported)
- Core Audio device open, real passthrough, real meters
- QU-32 detection by real device name; QU-32 32×32 USB routing
- Buffer sizes 32/64/128/256 on real hardware; xrun behaviour; long-run stability
- Measured latency (no measurement tool yet)
- Hot-unplug of a real USB device
- GUI interaction tests (only launch + render checked)

These are scheduled in docs/HARDWARE_VALIDATION.md.

Fixed test flake: the RtExchange stress test could finish before the reader
thread was scheduled on 2-core machines ("reads > 0" failed). The writer now
waits for the reader.

## Known limitations of the tests

- The virtual device paces with `sleep_until`, not a hardware clock. It
  can't reproduce Core Audio's real-time scheduling, I/O cycle or xruns.
- The allocation counter sees `operator new/delete` only, not direct `malloc`.
  Engine code doesn't call `malloc` directly, but JUCE internals were not audited.
- "Timing anomalies" is a heuristic and has only been tested with synthetic timestamps.
