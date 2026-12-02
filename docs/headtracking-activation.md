# Moto Buds+ head tracking: activation and retention

> [milestone-20261202-audio-headtracking.md](milestone-20261202-audio-headtracking.md) records the full working configuration. That covers AAC, the buds' low-latency mode, volume, the KernelSU modules and measured latency.

This note covers how head tracking gets switched on and kept running with Moto Buds+ on Scout, and every quirk seen so far. It complements [headtracking.md](headtracking.md), which records the original discovery investigation and the Bluetooth patches. Everything here was observed live on 2026-12-02. The phone was running the LineageOS 24.0 user build with the `scout_live_audio` KernelSU module for rendering. The buds used LHDCv5 at 48 kHz/24-bit.

## Status

Head tracking works from start to finish.

- **Sensor:** the buds show up as an `android.sensor.head_tracker(37)` sensor named `moto buds+` (vendor/product `02b0:02b0`).
- **Spatializer:** it picks that sensor automatically, reports `Actual RELATIVE_WORLD`, and gets about 95–100 poses per second while a 5.1 track plays. The measured yaw moves with the listener's head.
- **Getting there:** activation is fragile and depends on the buds. Retention depends on what content is playing. The sections below list each condition.

## The chain, and where it breaks

```
Buds firmware mode (0x030b)  ──►  HID SDP record published
        │                                   │
        ▼                                   ▼
RFCOMM control channel        HID Host (policy 100, patches 0001-0003)
                                            │  L2CAP 0x11/0x13
                                            ▼
                               UHID ─► /dev/hidraw0 ─► dynamic sensor sub-HAL
                                            │
                                            ▼
                               SensorService: type 37 "moto buds+"
                                            │  UUID matches routed A2DP address
                                            ▼
                               AudioService SpatializerHelper ─► setHeadSensor()
                                            │
                                            ▼
                     audioserver Spatializer: enables the sensor ONLY while
                     a track is active on the spatializer output
                                            │
                                            ▼
                        Pose controller ─► binaural renderer (5.1/7.1 only)
```

Each arrow can fail on its own. The quick checks are in the [diagnostics](#diagnostics) section.

## Activation quirks

### 1. The buds publish HID only in "spatial + tracking" mode

The buds are switched through the Motorola control command `0x030b` (state query `0x030a`) on RFCOMM service `fc9d9fe0-4899-11ee-be56-0242ac120002`. Frames are wrapped as `HEAD` + LE16 length + CRC32 + inner command + `TAIL`. The packet layout is in [headtracking.md](headtracking.md#motorola-control-command-and-codec-behavior).

| Payload | Meaning | HID exposed |
| --- | --- | --- |
| `00 00` | Spatial off | No |
| `01 00` | Spatial on, tracking off | **No, never seen** |
| `01 01` | Spatial on, tracking on | Yes |

- **The mode survives reconnects and power cycles.** After the case power cycle, the state query returned `[1, 1]` before any write.
- **Unsolicited events.** On connect the buds also send event `0x0310` (current mode, for example `[1, 1]`) and `0x0311` (`[1, 0]`, meaning unknown).
- **No acknowledgement.** The buds answer a `0x030b` write with an empty `0x030b` reply and a `0x030a` state event. They send nothing that confirms HID is ready.

### 2. Only one RFCOMM client at a time

The Moto Buds app (`com.motorola.motobuds`) holds the control channel while it runs, and a second RFCOMM connection to the same service fails. Any helper that sends `0x030b` has to stop the app first (`am force-stop`) and relaunch it afterwards. A product implementation should send the command through the app's existing connection, or make sure the app isn't connected.

Never `pm disable` or crash the persistent Dolby/Moto components to get the channel free. That triggered a RescueParty reboot on 2026-12-02.

### 3. Send `01 01` early in the connection

In the sessions that worked, `01 01` went out within about 10–20 s of the A2DP connection. The `01 00` sessions never exposed HID, and neither did changing the mode long after connecting in earlier tests. This is a pattern seen across sessions, not something proven. The safe procedure is to send `01 01` as soon as A2DP connects, then connect HID.

### 4. The HID SDP record answers inconsistently

- **The quirk:** the buds return zero records to an exact HID (`0x1124`) Service Search. They often do return the record to a broader Search Attribute query, and sometimes only to a later normal HID connect.
- **The patches** handle this in `packages_modules_Bluetooth`, in the hub repo under `patches/lineage-24.0/`:
  - 0001 connects HID once it's found late on a live A2DP link.
  - 0002 retries with the Search Attribute query.
  - 0003 makes one more connect attempt 4 s after a completed miss.
- **What to expect:** the first HID connect attempt after a reconnect often logs `NO_HID_RECORD`, and a second attempt about 20–25 s later succeeds. On 2026-12-02 the first try returned `connect=false` and the second ended in state 2 (connected).

### 5. Re-pairing resets the HID Host policy

Re-pairing reset the stored HID Host connection policy. The log showed `HID_HOST policy changed: 100 -> 0` and then `0 -> -1` during the bond. Until the policy is back to 100 (allowed), HID Host won't connect. Restore it with `BluetoothHidHost.setConnectionPolicy(device, 100)` (`HidHelper connect` does this) and then connect. Once restored, the policy survives later reconnects.

### 6. The sensor handle changes every connection

Each HID connection creates a new dynamic sensor, for example `0x03000005` and later `0x03000006`. AudioService rebinds by itself: `setHeadSensor with 0x0300000N` appeared about 2 s after HID connected. Nothing should store the handle.

### 7. Head-tracking modes and switches

- **Only one mode works.** The spatializer offers `DISABLED` and `RELATIVE_WORLD`. There's no screen-relative mode, though the screen sensor (`0x0b`) is registered.
- **Mode shows STATIC with nothing playing.** Right after the sensor binds, the actual mode is `STATIC`. It changes to `WORLD_RELATIVE` only when spatialized playback starts (see retention quirk 1).
- **Both switches must be on.** Android's Spatial Audio and Head tracking switches for the buds have to be enabled (`isHeadTrackerEnabled=true`). Each time the buds connect, AudioService briefly sets the desired mode to `DISABLED` and then back to `RELATIVE_WORLD`. That's normal.

## Retention quirks

### 1. The sensor runs only while the spatializer has a track

- **When it's on:** audioserver turns the sensor on when a track starts on the spatializer output and off when the last one stops. Between tracks the HID link stays connected, but the buds send no reports and `/dev/hidraw0` is quiet.
- **Pause and resume:** on 2026-12-02 the stream restarted on its own after a pause of about 18 s (pause at 22:44:01, resume at 22:44:19). It also came back after about ten off/on cycles between 22:32 and 22:44.
- **Sampling rate:** audioserver asks for 20 ms sampling, and sometimes 10 ms. Observed delivery was about 50–100 events per second.

### 2. Stereo content never reaches the spatializer

Head tracking only moves audio the spatializer renders. On Scout:

- **The spatializer only takes multichannel audio.** Its level is `MULTICHANNEL` and `Stereo Spatialization: false`. Spatialized masks are 5.1, 5.1 side, 7.1 and 7.1.4.
- **Stereo bypasses it.** A stereo track (`channelMask=0x3`, `isSpatialized=false`) plays on the normal A2DP output. The spatializer has 0 active tracks, the sensor stays off, and turning your head does nothing.
- **Dolby-decoded content ends up stereo.** `c2.dolby` decodes AC-3, E-AC-3 and Atmos (for example from Apple Music) to stereo, so it bypasses the Android spatializer even when the source is 5.1.
- **Content that rotates** must reach the mixer as 5.1/7.1 PCM. The verified case is a 6-channel FLAC in Twelve, with `isSpatialized=true` and `channelMask=0x3f`.

**Test file:** `/sdcard/Music/ht_test_51.flac` is 120 s, 48 kHz, 5.1. It has 440 Hz beeps on front-left and 660 Hz beeps on centre. With tracking working, turning your head left moves the beeps toward your right ear. Regenerate it with:

```sh
ffmpeg -f lavfi -i "aevalsrc='0.4*sin(2*PI*440*t)*lt(mod(t,1),0.3)|0|0.4*sin(2*PI*660*t)*lt(mod(t,1),0.3)|0|0|0':s=48000:d=120:c=5.1" -c:a flac ht_test_51.flac
```

Stereo head tracking would need either stereo spatialization or Dolby DAP's own pose path. DAP's path needs the Moto Buds app running and the stereo DAP instance in mode 9. Neither is verified on this build.

### 3. The buds can go silent while HID stays connected

This happened once, in the first session after re-pairing. Order of events:

1. **22:26:55** — HID connected (on the second attempt, about 60 s after A2DP). `01 01` had been sent about 30 s after A2DP.
2. **22:26:56–57** — audioserver turned the sensor on, off and on within about 1 s.
3. **22:26:58** — reports stopped after about 1.5 s of data.

What it looked like afterwards:

- HID Host stayed `HIDH_DEV_CONNECTED`.
- The buds still reported mode `[1, 1]`.
- `DynamicSensorHal: enable(1): success` was logged on every later turn-on.
- `/dev/hidraw0` gave **no reports at all**, so the fault is in the buds, not on the phone.

What didn't help:

- Sending `0x030b 01 00` and then `01 01` again.
- Restarting playback and toggling Android's head-tracking switch, which turned the sensor off and on again.

**What fixed it:** putting both buds in the case, closing the lid for a few seconds, then reconnecting and repeating the activation (`01 01`, then HID connect). After that, many sensor off/on cycles worked, so a quick toggle on its own isn't the trigger. The cause is still unknown. The leading guess is that the IMU stream wasn't properly started because the mode was set late or HID connected late in the session.

### 4. DAX can drop the buds from the spatializer list

Earlier on 2026-12-02, DaxService removed the buds from the spatializer-compatible device list about 1 s after spatial audio was turned on. This session the buds stayed listed (`getCompatibleAudioDevices` showed them as `bt_a2dp`, `isAvailableForDevice=true`). Check `HidHelper spat` if tracking stops after you change Dolby settings.

### 5. Codec

Stock MediaTek Bluetooth avoids LHDC for the head-tracking buds' address prefix (`54:2F:04`). On Lineage, tracking works on LHDCv5 48 kHz/24-bit, and failures in the discovery stage also happened on AAC. The codec isn't a factor at the moment.

### 6. Tuning

- **Prediction:** `audio.spatializer.prediction_duration_ms`. It's 240 for LHDCv5 with the buds in normal mode and 150 for AAC with the buds' low-latency mode on (the milestone setting). The value is read when the pose controller is created, which happens on a new head sensor or output attach. The pose predictor is least-squares.
- **Auto-recenter:** the default 6 s window and 0.18 rad threshold. If the listener holds still at an angle, the image recenters after about 6 s. That's expected AOSP behaviour, not drift.

## HID report format

These are the reports the phone actually receives on `/dev/hidraw0`. The descriptor is a 172-byte sensor-page (`0x20`) custom usage (`0xe1`) descriptor. It has feature reports 5 and 6, which the dynamic sensor HAL uses for reporting and power state, and input report 7.

```
07 | d3 1a | 58 f2 | 46 53 | d5 01 | 47 03 | 6d 03 | 00
id | rotation vector x,y,z (int16) | angular velocity x,y,z (int16) | discontinuity counter
```

SensorService exposes each report as a type-37 event with 7 values. These are a rotation vector in radians, angular velocity in rad/s, and the discontinuity count. A changing counter tells the pose controller to drop its history.

## Activation procedure

Use the root helper (`HidHelper`, a dex run through `app_process`). It lives outside the repo, in `scout_dump/hidhelper`, and `on_connect3.sh` automates these steps:

1. Wait for A2DP `STATE_CONNECTED` and then wait 3 s.
2. `am force-stop com.motorola.motobuds`.
3. `HidHelper spp 1 1`. Confirm `state after: [1, 1]`, and retry up to 3 times.
4. `HidHelper connect`. This sets HID policy 100 and connects. Repeat every 20–25 s until `dumpsys sensorservice` lists `head_tracker(37)`. Six tries is the limit.
5. Relaunch the Moto Buds app.
6. Start 5.1 playback and confirm poses are flowing (see [diagnostics](#diagnostics)).

If the sensor is listed but no events arrive during 5.1 playback, do the case power cycle from retention quirk 3 and start again from step 1.

## Diagnostics

```sh
A="adb -s ZN4223RWL5"
# HID link and policy
$A shell 'dumpsys bluetooth_manager | grep -E "HIDH_DEV|HID_HOST policy"'
# sensor present, who enabled it, last events
$A shell 'dumpsys sensorservice | grep -E "head_tracker|0x0300000. pid" ; dumpsys sensorservice | grep -A3 "moto buds+: last 10 events"'
# spatializer: tracks, actual mode, bound sensor, pose rate
$A shell 'dumpsys media.audio_policy | grep -E "Num Active Tracks|Actual|HeadSensorHandle|setHeadSensor" ; dumpsys media.audio_policy | grep -A2 PerSecondHistory'
# is the playing track spatialized?
$A shell 'dumpsys audio | grep state:started'
# HAL enable/disable
$A shell 'logcat -d | grep DynamicSensorHal | tail'
# ground truth: are the buds sending anything?
$A shell "su -c 'timeout 2 cat /dev/hidraw0 | od -An -tx1 | head'"
```

| Symptom | Layer | Action |
| --- | --- | --- |
| No `head_tracker(37)` sensor, HID state 0 | Buds mode / SDP / policy | Check `0x030a` is `[1, 1]` and the HID policy is 100, then repeat the connect. |
| Sensor present, `Num Active Tracks: 0` | Content | Play 5.1/7.1 PCM. Stereo won't rotate. |
| Track active, `isSpatialized=false` | Content/routing | The track is stereo or Dolby-decoded. Use a multichannel PCM source. |
| `enable(1): success` but hidraw is empty | Buds firmware | Do the case power cycle and activate again. |
| Poses flowing but no audible rotation | Renderer | Check the binaural renderer, which is the `scout_live_audio` module on the test phone. |

## Open items and product direction

- **Activation bridge.** Activation needs root and a helper today. The product fix is a Scout companion bridge that sends `01 01` on connect, through the Moto app's connection or with the app quiet. It should do this only for bonded Moto Buds+ with Android head tracking enabled, and then rely on patches 0001–0003 for HID. It must not send the command to other headphones.
- **Silent-stream cause.** Find out why the stream stopped (retention quirk 3). Test the timing of `01 01` and of the HID connect against stream health, starting from a fresh connection each time.
- **Stereo head tracking.** Choose between stereo spatialization in the spatializer effect and the Dolby DAP pose path for stereo content such as Apple Music.
- **Moving into the ROM.** The renderer and the related audio fixes still come from a KernelSU module and need to move into the ROM build.
