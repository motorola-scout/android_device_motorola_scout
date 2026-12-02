# Milestone 2026-12-02: Moto Buds+ AAC, head tracking and volume

This records the first configuration where everything works together on Scout with Moto Buds+, as confirmed by the owner:

- AAC playback.
- Head-tracked spatial audio, for both 5.1 content and Dolby-rendered stereo.
- Working volume keys.
- Low latency.

It covers every setting, where each one lives, what has to be repeated after a reconnect or reboot, the measured latency, and the open issues. The activation and retention quirks have their own page, [headtracking-activation.md](headtracking-activation.md). The original discovery work is in [headtracking.md](headtracking.md), and the offload background is in [audio-offload-dolby.md](audio-offload-dolby.md).

## Software baseline

| Item | Value |
| --- | --- |
| ROM | LineageOS 24.0 user build, "Built by Bhupendra Sharma", build date 2026-12-01 17:41 UTC |
| Vendor fingerprint | `motorola/scout_g_sys/scout:17/A171VCH.41-15/ef707c-3e9297:user/release-keys` |
| Kernel | 6.1.157-android14-11 GKI |
| Root | KernelSU 3.3.1 (no metamodule). Module `system/` trees are **not** auto-mounted, so modules bind-mount from `post-fs-data.sh` |
| Bluetooth patches in ROM | Hub `packages_modules_Bluetooth` 0001–0005: late classic HID connect, SDP attribute retry, HID retry after a completed miss, opt-in LHDCv5 low-latency trial, and software encoding kept for non-speakers |
| Framework patches in ROM | Hub `frameworks_base` 0011: speaker-only A2DP guard in `BtHelper`. Hub `frameworks_av` 0001–0007: Dolby DAP pose forwarder, A2DP spatializer handoff, DAP worker wakeup |

## Working configuration

### On the buds

| Setting | Value | How it is set | Persistence |
| --- | --- | --- | --- |
| Spatial/tracking mode | `01 01` (spatial + head tracking) | Motorola RFCOMM command `0x030b` | Stored in the buds and survives power cycles |
| Low-latency mode | On | Set by the owner in Settings | Stored in the buds. Delay report drops from **150 → 100 ms** on AAC, SBC and LHDCv5 |

### On the phone: properties

| Property | Value | Source | Notes |
| --- | --- | --- | --- |
| `ro.bluetooth.a2dp_offload.supported` | `true` | vendor | |
| `persist.bluetooth.a2dp_offload.cap` | `sbc-aac` | vendor | |
| `persist.bluetooth.a2dp_offload.disabled` | **`true`** | Developer options ("Disable Bluetooth A2DP hardware offload") | Persistent override of the ROM default (`false`). The offload-disabled audio policy is loaded, so everything uses software encoding |
| `bluetooth.a2dp_offload.speakers_only` | `true` | `system.prop` | Guard switch for hub `frameworks_base` 0011 |
| `persist.bluetooth.a2dp_offload.coex_buf_count` | `5` | `system.prop` | MTK buffer reservation |
| `persist.bluetooth.disableabsvol` | **`true`** | Developer options ("Disable absolute volume") | Required: see the volume issue below. Applies after a Bluetooth reconnect |
| `audio.spatializer.prediction_duration_ms` | **`150`** | KernelSU module `scout_a2dp_guard` `system.prop` (ROM `system.prop` updated to match) | Read when the spatializer creates its pose controller |
| `bluetooth.a2dp.lhdcv5.prefer_low_latency` | `false` | default | The phone-side LHDC low-latency trial is **off**. See the rejected experiments |
| `sys.audio.dap_pose_event_driven` | `true` | ROM | Dolby forwarder wakes on each pose |
| `ro.vendor.audio.dolby_dap_headtracking` | `true` | ROM | Stereo head tracking through Dolby DAP |
| `ro.vendor.audio.scout_a2dp_spatializer_handoff` | `true` | ROM | |
| `ro.audio.spatializer_enabled` | `true` | ROM | |

### On the phone: codec

AAC, 44.1 kHz, 16-bit, stereo, constant bitrate, 23 ms encoder interval, MTU 663. **A reconnect returns to LHDCv5**, so AAC has to be selected again each time (see [After a reconnect](#after-a-reconnect)).

### On the phone: KernelSU modules

| Module | Contents | Purpose |
| --- | --- | --- |
| `scout_live_audio` v1 | `post-fs-data.sh` binds: the Scout binaural spatializer (`libscoutspatializer.so` over `/vendor/lib64/soundfx/libspatializer.so`), patched `libaudioprocessing.so` (AudioMixer upmix) and `libaudiopolicymanagerdefault.so` (48 kHz USB mixer), and the vendor audio policy XMLs (USB through the AOSP ALSA HAL) | The 5.1/7.1 renderer that actually rotates with head pose. Dolby stays intact |
| `scout_a2dp_guard` v2 | `sepolicy.rule`: `allow system_server bluetooth_a2dp_offload_prop file { read open getattr map }`. `system.prop`: `audio.spatializer.prediction_duration_ms=150` | Lets the ROM's speaker-only guard read the offload properties, and keeps the prediction tuning across reboots |

### Live verification at the milestone (23:37)

- **Codec:** `Current Codec: AAC`, buds delay report `1000` (100.0 ms), 0 packets dropped or flushed, all PCM reads on time.
- **Volume:** `mAvrcpAbsVolSupported: false`, so the phone attenuates the audio itself.
- **Head tracking:**
  - HID state 2 (connected) on the first try after the reconnect.
  - Type-37 `moto buds+` sensor present.
  - Samples flowing at about 50–100 Hz.
- **Dolby forwarder:** `DAP head tracking: output=<a2dp> ... rotation_0x203=46290 last_error=0 event_driven=1 requested_sensor_period_ms=20`.
- **5.1 path:** `isSpatialized=true`, `channelMask=0x3f`, actual mode `RELATIVE_WORLD`, Scout Binaural Spatializer effect on the `SPATIALIZER` thread.

## Measured latency

AudioFlinger's own "Threadloop write latency" is measured from write to playout and includes the buds' reported delay.

| Path | AAC + buds low latency (milestone) | LHDCv5, buds normal mode (before) |
| --- | --- | --- |
| Buds delay report | 100 ms | 150 ms |
| Mixer block | 1014 frames @ 44.1 kHz = 23 ms | 960 frames @ 48 kHz = 20 ms |
| Stereo A2DP write → ear | **avg 116.5 ms** (91–141) | avg 181 ms (max 380) |
| Spatializer write → ear | **avg 138.5 ms** (60–224) | avg 203 ms (max 314) |
| Head sensor → phone | ~23 ms (sensor timestamp vs. boot clock) | similar |

The estimated motion-to-sound time on the 5.1 path is **about 160–175 ms**: sensor about 10–25 ms, block wait about 12 ms, write → ear about 139 ms. That's down from about 230–250 ms. The 150 ms prediction roughly matches.

## Issues found and how each was resolved

1. **The Buds+ didn't expose HID after re-pairing.** Re-pairing reset the HID Host policy (100 → 0 → −1). Fix: set the policy to 100, send `01 01` early, and connect HID; a retry is often needed after the first `NO_HID_RECORD`. Details in [headtracking-activation.md](headtracking-activation.md).
2. **Rotating your head did nothing.**
   - Stereo content never reaches the AOSP spatializer (`MULTICHANNEL` only), and the spatializer turns the sensor on only while it has an active track.
   - 5.1 PCM (for example a 6-channel FLAC in Twelve) uses the AOSP path. Stereo is head-tracked by Dolby DAP through the forwarder.
3. **The buds stopped sending IMU data while HID stayed connected.** Recovery is a case power cycle, or sometimes pause and resume, or `HidHelper recycle`. The cause is still unknown. It happened much more often with the buds' low-latency mode on and with codec renegotiations right before the sensor was turned on. See [headtracking-activation.md](headtracking-activation.md#3-the-buds-can-go-silent-while-hid-stays-connected).
4. **AAC to the buds was silent with offload enabled.**
   - Hub `frameworks_base` 0011 skips its guard unless it can read `ro.bluetooth.a2dp_offload.supported`, and SELinux denied `system_server` that read (`avc: denied { read } ... bluetooth_a2dp_offload_prop`).
   - AudioService then reported AAC, AudioPolicy picked the MTK primary hardware port, and Bluetooth ran a software session, so nothing played.
   - Fix: the `scout_a2dp_guard` SELinux rule. A build-time alternative is the exported Stage 3a patch, which drops the denied reads from `BtHelper`.
5. **The volume keys did nothing on AAC with the buds in low-latency mode.** The phone sent AVRCP `SetAbsoluteVolume` (for example 110 → 59), but the buds never answered with a `VolumeChanged` notification or changed level. Fix: `persist.bluetooth.disableabsvol=true`, then reconnect.
6. **Audio dropouts in the middle of playback.**
   - Phone-side A2DP counters stayed clean during a 4-minute capture: 0 dropped, 0 flushed, a steady enqueue rate.
   - Wi-Fi is on 5 GHz.
   - One real gap was Twelve failing to load a queue item (`NOT_FOUND`).
   - Any remaining gaps happen over the air or in the buds' 100 ms buffer. Watch this.

## Rejected experiments (do not repeat)

- **Phone-side LHDCv5 low latency** (`bluetooth.a2dp.lhdcv5.prefer_low_latency=true` with patch 0004). It cuts the encoder interval to 10 ms and the spatializer block to 480 frames, but head tracking stalled repeatedly. The owner's verdict was "the rate broke it", so it was reverted.
  - The AOSP spatializer always requests a 10 ms sensor period; it's hard-coded in `Spatializer::checkPoseController_l`.
  - The Dolby forwarder defaults to 20 ms (`sys.audio.dap_sensor_period_ms`).
  - The shared sensor therefore gets reconfigured while it's streaming.
- **Repeated codec renegotiation just before the sensor turns on** tends to leave the IMU stream silent.
- **Headphone DSP offload** is still deferred: the policy parse failed, and the spatializer only exists on the software route. See `DEFERRED_OFFLOAD.md` in the agent job.

## Unexplained observations

- **Stereo tracking lag:** the owner perceived about 1 s of lag on head-tracked stereo. Pose delivery measured about 23 ms, and the phone side of the Dolby path is tens of milliseconds, so the suspect is smoothing inside `libswdap.so`. An A/B against the 5.1 AOSP path is pending.
- **Spontaneous reboot:** the phone rebooted at about 22:58 with boot reason `reboot,` and no shell origin. Not investigated.

## Operating procedures

### After a reboot

The KernelSU modules restore the SELinux rule, the prediction value and the renderer. `persist.*` values survive. Nothing else is needed.

### After a reconnect

1. Head tracking: run `on_connect3.sh` (see the tools below). It does the following:
   1. Waits for an A2DP disconnect and reconnect.
   2. Force-stops the Moto Buds app.
   3. Sends `01 01`.
   4. Connects HID, retrying until a type-37 sensor appears.
   5. Restarts the app.
2. Codec: `CodecHelper aac`. It selects AAC 44.1 kHz/16-bit/stereo at the highest priority.
3. Check:
   - `dumpsys bluetooth_manager | grep "Current Codec"` shows AAC.
   - The delay report is 1000.
   - `dumpsys sensorservice` shows `head_tracker(37)` with recent events.

### When head tracking stalls

Signs: no new `moto buds+` events during playback and an empty `/dev/hidraw0`. Try in this order:

1. Pause for a few seconds, then resume.
2. `HidHelper recycle`, which sets the HID policy to 0 and back to 100, then reconnects.
3. A case power cycle followed by the reconnect procedure.

## Tools (not part of the ROM)

These are root helpers run through `app_process`. Their sources and dex files are kept with the private milestone snapshot; they are not committed here.

| Tool | Commands | Notes |
| --- | --- | --- |
| `HidHelper` | `spp <a> <b>` (Motorola `0x030a`/`0x030b` over RFCOMM `fc9d9fe0-…`), `connect` (HID policy 100 + connect), `recycle` (policy 0 → 100 + connect), `spat` (Spatializer availability and compatibility) | Stop `com.motorola.motobuds` before `spp`; it holds the RFCOMM channel |
| `CodecHelper` | `status`, `aac`, `lhdc` (LHDCv5 48 kHz/24-bit; the vendor `BluetoothCodecType` is copied from the selectable capabilities because the public builder rejects type 7), `reneg` | Uses the hidden `BluetoothA2dp.getCodecStatus` / `setCodecConfigPreference` through reflection |
| `on_connect3.sh` | | Reconnect automation |
| `ht_test_51.flac` | | 120 s 5.1 test: 440 Hz beeps front-left, 660 Hz centre |

## Next build TODO

- Fold `scout_a2dp_guard` into the ROM. Either apply the Stage 3a `BtHelper` patch or add the `system_server` property read in product private sepolicy, after checking it against platform neverallows.
- Rebuild `scout_live_audio` contents into the ROM. These are the Scout binaural spatializer, the AudioMixer upmix fix and the USB policy.
- Product bridge: send `01 01` and connect HID automatically on Buds+ connect when Android head tracking is on, scoped to bonded Moto Buds+ only.
- Find out why AAC isn't kept as the codec preference across reconnects.
- Consider making absolute volume disabled per device (Buds+) instead of globally.
- Investigate the IMU stream stalls, the stereo DAP lag and the remaining dropouts.
