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
