# Always-on display on scout (CSOT NT37706)

## Current release behaviour
- AOD stays in `DOZE` (`doze_suspend_display_state_supported=false`): with `DOZE_SUSPEND`
  the panel stops showing the image 3-5 s after the hand-off.
- AOD brightness uses the framework minimum (`config_screenBrightnessDozeFloat` not set). The
  copied stock value 0.5 drove the panel's AOD mode far too bright and made the AOD fade out.
- `config_powerDecouple{AutoSuspend,Interactive}ModeFromDisplay=true`: the display suspend
  blocker is released during AOD (`mHoldingDisplaySuspendBlocker=false`,
  `mHalAutoSuspendModeEnabled=true`). Actual suspend while AOD shows is still to be measured
  unplugged with no adb session.
- `configs/idc/fts_ts.idc` (`touch.enableForInactiveViewport=1`) keeps touches flowing to
  SystemUI in DOZE: double-tap to wake and AOD fingerprint both work.

## Open issue: the panel lights only a top window in AOD mode
Screen-off happens in two phases:
1. Display `ON`, composer power `On`: the keyguard fades into the AOD layout with the panel
   still in normal mode. Everything is visible.
2. 2-3 s later display `DOZE`, composer power `Doze`: the NT37706 driver
   (`dsi-panel-mot-csot-nt37706-667-1220x2712-dphy-vdo-120hz.ko`, `panel_doze_enable`)
   switches the panel into its AOD low-power mode. From then on only roughly the upper half of
   the panel is lit.

Evidence (2026-12-01): `screencap` in phase 2 contains the full AOD frame (large clock,
UDFPS icon, battery %), and the MTK composer composes all layers with
`partial_update_support:0`, but the panel shows only the top part. The large two-line clock is
cut through the middle; the small clock (top-anchored) is fully visible; the UDFPS icon and
battery text at the bottom disappear even with the small clock, so it is a fixed lit window,
not an APL/power budget. Brightness is the same in both phases (3.87 nits). Stock Moto's own
AOD UI is laid out inside that window.

Driver strings of interest: `panel_doze_enable`, `panel_doze_disable`,
`panel_doze_get_mode_flags`, `backlight_level %d aod_light_mode %d`, `bl_tb_aod_apl`.

### Planned fix (option 1, chosen)
Make the panel's AOD mode light the full height: find the partial-area / AOD window command
sent by `panel_doze_enable` (MIPI DCS partial area 0x30 + partial mode 0x12, or a vendor
command) via Motorola's published kernel source for scout if available, otherwise from the
module's command tables, and drive the full window. Then also confirm the panel's internal AOD
refresh rate (AOD should run at the lowest rate the panel supports).

Fallback (option 2): lay out the AOSP AOD inside the panel's top window (top-anchored clock,
no bottom indication area), as Moto does.

Workaround meanwhile: use a small/top-anchored lock screen clock.

## Power while AOD shows (measured 2026-12-01)
In `DOZE`, SystemUI's DreamService holds `DOZE_WAKE_LOCK 'dream:doze'` for the whole AOD
period (AOSP design: in DOZE the CPU is expected to keep updating the frame). The display
suspend blocker is released, but this wakelock alone keeps the SoC out of suspend
(suspend_stats success stayed 0). Deep sleep with AOD therefore requires `DOZE_SUSPEND`, which
depends on the panel AOD-window fix above. Until then AOD costs standby power; with AOD off the
phone suspends normally.

## DOZE_SUSPEND retest (2026-12-01, owner-observed)
Forced `DOZE_SUSPEND` again on the current build: display/composer reached `DozeSuspend` and
the SoC suspended (suspend_stats success 0 -> 16), but the AOD image disappeared again. Parked
together with the AOD window fix above; the owner rarely uses AOD, so the release ships DOZE.

## Root causes from the panel driver source (2026-12-03)
Source: `MotorolaMobilityLLC/kernel-kernel_device_modules-6.1` tag `MMI-A171VCH.41-15`,
`drivers/gpu/drm/panel/dsi-panel-mot-csot-nt37706-667-1220x2712-dphy-vdo-120hz.c`.

### Top-half window
- Panel init writes the NT37706 AOD window register:
  `0x8D 00 00 04 C3 00 00 05 87`, which covers columns 0-1219 and rows 0-1415.
- `panel_doze_enable` only sends `0x39` (idle mode on). In idle/AOD mode the panel shows only that window, 1416 of 2712 rows.
- Moto's disabled `panel_doze_area` code moves a 1080-row window between y 336 and 744 for burn-in protection. It never makes the window larger.
- Live test: writing a full-height window (`0x8D ... 0A 97`) through `/proc/motUtil` during DOZE gave grey noise in the
  rows past the panel's AOD memory. The AOD memory holds roughly 1416 rows, so a full-height AOD is not possible.
  The window can be moved, not enlarged.
- Raw DCS writes for tests: `echo "0x39 <len> <reg> <data...>" > /proc/motUtil` as root (len counts the reg byte).

### DOZE_SUSPEND blanking
- DOZE: the DSI switches to command mode (`panel_doze_get_mode_flags` 3584) and SurfaceFlinger keeps presenting about every 16 ms.
- DOZE_SUSPEND: the composer (stock `hwcomposer.mtk_common.so`, `ro.vendor.mtk_aod_support=1`) disables the CRTC with doze active.
  `mtk_output_dsi_disable` keeps the panel powered, then enters ULPS, stops DSI and powers the PHY off. The image goes away right at
  that moment, about 3-4 s after screen-off.
- Ruled out live: the ESD check (`esd_check:0`), the idle manager (`enable_idlemgr:0`), the backlight level (2000 written,
  still black), and the SoC deep idle states (cpuidle mcusysoff/system-vcore disabled, still black).
- Conclusion: this panel/firmware does not hold the AOD image once the link is off. Fixing it would need a change to the vendor
  DRM/panel modules (e.g. keep the link out of ULPS, or periodic refresh like MTK AOD-SCP, which is not loaded on scout).

### How stock gets DOZE_SUSPEND to work (2026-12-03)
- Stock SystemUI is AOSP doze plus `MotoBurnInController`. It uses DOZE_SUSPEND (`doze_suspend_display_state_supported=true`) and takes a
  `DelayDrawWakeLock` (draw wakelock, 100 ms) on each minute tick to push a new frame. So stock expects the panel to hold
  the image with the link off. `config_dozeAlwaysOnDisplayWithDIC` only changes SystemUI's screen-off animation and burn-in area.
- The kernel modules, stock composer (`hwcomposer.mtk_common.so`) and Moto panel HAL are the same on our build.
- The difference is SurfaceFlinger. Stock `/system/bin/surfaceflinger` is MediaTek's customised build:
  - async power mode: `setPhysicalDisplayPowerModeAsync`, `notifyAsyncPowerModeDone`, matching the composer's `AsyncPowerModeThread`;
  - `fixDozeRefreshrate` (locks the refresh rate before doze power changes);
  - `debug.sf.force_set_doze_before_suspend`, `debug.sf.doze_must_contain_notification_shade`, `vendor.hw.sf.dozeIdleTimerIntervalMs=50`.
  Lineage SF ignores these. The composer's `setPowerMode(DOZE_SUSPEND)` takes ~1.07 s on our build, which looks like a timeout.
- Ruled out: locking 60 Hz before DOZE_SUSPEND (still blank).
- Next step if pursued: reverse the stock SF DOZE/DOZE_SUSPEND sequence and the composer's handlePowerModeChange, then port the
  needed behaviour into our frameworks/native SurfaceFlinger.

## DOZE_SUSPEND root cause and fix (2026-12-03)

SystemUI goes straight from ON to DOZE_SUSPEND. The kernel only does its doze switch (the DSI goes from video to command mode
and the panel enters idle mode) when `doze_active` changes while the CRTC stays active. On ON → DOZE_SUSPEND that switch runs
inside the CRTC disable instead:

- the video stream has already stopped, so a CMDQ packet waits on GCE event 162 until its 1 s timeout
  (`mtk_crtc_cmdq_timeout_cb`); this is the ~1.07 s composer `setPowerMode`;
- then `panel_doze_enable: 0 -> 1` runs, but no frame is ever written in command mode, so the panel shows nothing.

Driving SurfaceFlinger directly confirmed this:

| Sequence | Result |
|---|---|
| DOZE → wait 1.5 s → DOZE_SUSPEND | image kept, 51 ms |
| DOZE → DOZE_SUSPEND immediately | blank |
| DOZE → forced repaint → 100 ms → DOZE_SUSPEND | image kept |

The fix is in SurfaceFlinger: `frameworks_native` patch 0001 in the hub. When `debug.sf.force_set_doze_before_suspend=1`
(the stock MediaTek vendor prop, already set in `vendor_stock.prop`) and the display is ON, SurfaceFlinger applies DOZE,
composes one frame, waits 100 ms, then applies DOZE_SUSPEND.
