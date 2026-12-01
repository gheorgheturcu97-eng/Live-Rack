# Hardware validation — Mac mini M4 Pro + Allen & Heath QU-32

**Status: NOT YET PERFORMED.** Nothing in this project has been run on macOS,
Core Audio, Apple Silicon or a QU-32 yet. Phase 1 was developed and tested on
a Linux x86_64 cloud VM with no audio hardware (see TESTING.md). This document
is the procedure for the first real-hardware session. Record every result in
the log table at the end. Leave a row blank if you didn't run that step.

---

## 1. Facts about the QU-32 that shape the design

Sources: Allen & Heath support articles and the Qu user guide (links at the
end). Everything still has to be confirmed on your mixer and firmware.

| Fact | Consequence for LiveRig |
|---|---|
| USB-B streaming is **32 × 32** and Core Audio class-compliant (no driver on macOS). | The Mac sees one device with 32 inputs and 32 outputs. |
| **USB returns are hard-mapped 1:1 to input channels 1-32** (USB In *n* → Ch *n*). ST1-3 cannot be sourced from USB-B. | A processed signal can only come back on a mono channel 1-32, and that channel's input source must be set to USB. |
| A channel takes its input from **either** the local preamp **or** USB, never both. **Qu has no USB insert point.** | You **cannot** send Ch 1 to the Mac and return it to Ch 1. Every processed signal uses **two** channels: a local source channel and a USB-return channel. With 32 channels, **at most 16 inputs can be processed** this way. "32 processed channels back to the QU-32" is **not possible on this mixer**. |
| USB sends (32 tracks) are patchable in *Setup › I/O Patch › USB Audio*. Tap point is global: **Insert Send** (post-preamp, no processing, default) or **Direct Out**. | Use Insert Send so the Mac receives the dry preamp signal. |
| The global USB source must be **USB B Streaming** (not Qu-Drive). | Required for returns. |

### Digital feedback loop hazard (important)

If a channel is sourced from USB **and** its own USB send is patched back to
the Mac **and** the Mac routes that input to the same-numbered output, the
signal goes round the loop every buffer. With any gain above unity this runs
up to digital full scale and reaches the PA.

LiveRig therefore:

- starts with **every output unrouted** (silent) on a new install;
- starts with **outputs muted** each time a device is opened (configurable);
- offers a **"1-16>17-32"** routing preset that never feeds output *n* from input *n*;
- labels the **1:1** preset with a feedback warning.

You must still make sure the mixer patch can't form a loop (section 3).

---

## 2. Recommended QU-32 layout ("split")

```
Mic/line → Ch 1-16 (source: Local) ──Insert Send──► USB Out 1-16 ──► Mac In 1-16
                                                                      │ LiveRig
Ch 17-32 (source: USB) ◄── USB In 17-32 ◄──────────────────────────── Mac Out 17-32
```

- **Ch 1-16** – real inputs. Keep them **unassigned from LR** while processing is
  in use, but keep them feeding **monitor auxes** if you want zero-added-latency
  stage monitors.
- **Ch 17-32** – processed returns. Assign these to LR and the other buses
  that should get processed audio.
- **USB Out 17-32** – patch these to something that is **not** Ch 17-32
  (for example mixes or LR for recording/broadcast), or leave LiveRig inputs
  17-32 unrouted, which the split preset does.

Other splits work too, for example 24 local + 8 processed vocals. In LiveRig,
route Mac In *k* → Mac Out *m* for each processed channel, where Ch *k* is
local and Ch *m* is set to USB, with *k* ≠ *m*.

### Hardware fallback (keep this on the mixer at all times)

Store two scenes on the QU-32:

1. **"LIVERIG"** – the split above: Ch 17-32 to LR, Ch 1-16 off LR.
2. **"DIRECT / NO MAC"** – Ch 1-16 to LR, Ch 17-32 off LR.

If the Mac, the USB cable or LiveRig fails during a service, recall scene 2.
That is the real fail-safe. The software has no hardware bypass, and a
software bypass does nothing once the computer is gone. Test the scene recall
during setup and check that the scene filters don't block the routing changes.

---

## 3. Mixer setup checklist

1. Setup › I/O Patch › USB Audio: USB send source = **Insert Send**; patch USB Out 1-16 = Ch 1-16.
2. Global USB source = **USB B Streaming**.
3. Ch 17-32 input source = **USB**. Trim at 0 dB to start.
4. Confirm no USB Out track is patched to a channel that is sourced from USB
   **and** routed back to the same channel by LiveRig.
5. Store scenes "LIVERIG" and "DIRECT / NO MAC". Test recall.
6. **PA amplifiers off or muted** for every step in section 4 until step 4.7.

---

## 4a. Windows PC differences

- Install the **Allen & Heath Qu USB driver (ASIO/WDM)** before connecting the QU-32.
- In LiveRig choose driver **ASIO** and the Allen & Heath device. The status
  shows "Allen & Heath Qu driver" if the model isn't in the driver name.
- Set the buffer size in the **Driver panel** (Allen & Heath control panel),
  then select the same value in LiveRig and press Open device.
- Probe: `liverig-probe.exe list`, then
  `liverig-probe.exe run --type ASIO --device "<driver name>" --buffer 64 --seconds 30`.
- Steps 4.3–4.11 below apply unchanged. Microphone permission (4.2) does not apply on Windows.

## 4. Test procedure on the Mac

Build first (see README). Then, with the QU-32 connected:

| # | Step | Command / action | Pass criteria |
|---|---|---|---|
| 4.1 | Device detection | `liverig-probe list` | QU-32 listed and flagged "looks like a Qu-32"; **record the exact device name**; 32 in / 32 out; 48000 Hz offered; note the buffer sizes listed. If the flag is missing, the name pattern in `discovery::isLikelyQu32` needs updating. |
| 4.2 | Microphone permission | Run 4.3 from Terminal | macOS asks for microphone access for Terminal; allow it. Without it, inputs read as silence. |
| 4.3 | Input metering, 64 samples | `liverig-probe run --device "<name>" --buffer 64 --seconds 30` | State `Running` every second; input level follows a test signal on Ch 1; outputs muted (default routing none). Record DSP load, xruns, anomalies. |
| 4.4 | Buffer sweep | repeat 4.3 with `--buffer 32`, `128`, `256` | Opens exactly that size or fails with a clear message (no fallback). Record xruns per minute for each size. |
| 4.5 | Reported latency | from 4.3/4.4 output | Record the driver-**reported** in/out latency. This is **not** a measurement. |
| 4.6 | Device loss | during a `run`, unplug USB for 10 s, replug | State goes `Device lost` with a message; **no other device is opened**; with auto-reconnect it returns to `Running` with the same settings. |
| 4.7 | Audio return (PA still off) | `run ... --route split --unmute --seconds 60`, mixer as section 3 | Ch 17-32 meters on the QU-32 show the signal from Ch 1-16. No runaway levels. |
| 4.8 | GUI app | open LiveRig.app, choose the QU-32, 48000, 64, Open device | Meters move, status shows Running, mute button works, routing preset applies, settings persist after relaunch. |
| 4.9 | Stability | GUI or probe, 64 samples, `--seconds 3600` | Record xruns, timing anomalies, max callback interval over 1 hour. Repeat at 128 if 64 shows xruns. |
| 4.10 | Round-trip latency (measured) | **tool not implemented yet** (next step) | — |
| 4.11 | Fallback scene | recall "DIRECT / NO MAC" with LiveRig running, then quit LiveRig | Audio continues from Ch 1-16. |

### Results log

| Date | Step | macOS / build | Buffer | Result | xruns | Notes |
|---|---|---|---|---|---|---|
| 2026-12-01 | 4.1 | Mac mini M4 Pro, Phase 1 GUI | — | PASS | — | Device listed as **"QU-32 Audio"**, 32 in / 32 out, 48000 Hz offered (user photo) |
| 2026-12-01 | 4.3 / 4.8 | Mac mini M4 Pro, Phase 1 GUI | 64 | PASS (inputs) | driver n/a, total 0 | Running at 48000/64; signal on several inputs; driver-**reported** latency in 92 + out 92 = 184 samples (3.83 ms, not measured); engine DSP load avg 0.7 %, peak 3.2 %; 0 timing anomalies; max callback interval 1.41 ms over 13,411 callbacks (~18 s). Outputs muted: output path not yet tested. |
| 2026-12-01 | recording | Mac mini M4 Pro, recording build | 64 | PASS (user photo) | — | 32-track recording of 2 h 14 min 36 s, no dropped blocks listed. Engine status at that time: DSP load avg 0.7 %, **peak 68 %**, 2 timing anomalies, max callback interval 2.81 ms over 6.27 M callbacks. Cause of the 68 % peak not yet known (plugin load / UI / disk?) — to investigate. |

---

## Sources

- Allen & Heath support, *Qu: Routing audio to and from a DAW* —
  https://support.allen-heath.com/hc/en-gb/articles/4403019846033
- Allen & Heath support, *Qu-Drive / USB Audio* —
  https://support.allen-heath.com/hc/en-gb/articles/4402943975569
- Qu Mixer User Guide (AP9372), USB audio streaming pages —
  https://www.manualsdir.com/manuals/645605/allenheath-qu-32.html?page=63
- Allen & Heath forum, *Qu24 + Waves SuperRack Performer* (no USB insert on Qu) —
  https://forums.allen-heath.com/t/qu24-waves-superrack-performer/14575
- Allen & Heath forum, *USB-B Stream on QU-32* (32 returns hard-mapped to Ch 1-32) —
  https://community.allen-heath.com/?p=51561
