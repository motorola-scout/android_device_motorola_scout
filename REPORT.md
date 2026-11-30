# Scout Display Device Config

## Implementation

The device physical display ID is `4627039422300187648`; its low byte is port
`0`. Android therefore loads `display_port_0.xml` from
`/vendor/etc/displayconfig/` after checking product first. The display config
loader tries, in order, the stable ID form `display_id_<id>.xml`, the ID with
the stable bit removed, and then `display_port_<port>.xml`. It checks the
product partition before vendor. This device has no product display config, so
the vendor file installed by `device.mk` is selected.

The XML's screen brightness curve preserves the stock Moto nits and normalized
backlight points. The HBM transition is set at normalized backlight `0.700787`,
the stock 500 nit point. Native HBM requires at least 10,000 lux and uses the
stock 60 second minimum, 1,800 second maximum, and 86,400 second window. Thus
the current framework fallback, which permits full backlight at ordinary lux,
will instead cap the normal range at the stock HBM transition. The stock
brightness points above that transition remain available to the native HBM
path.

HDR brightness is provided through Android 17's `hdrBrightnessConfig`. In low
ambient light, the allowed display brightness ends at the 500 nit transition.
At 10,000 lux it can use the HBM range. The SDR-to-HDR ratio curve gives a
5.4348 ratio at the measured 92 nit SDR white point, corresponding to the HWC
500 nit desired maximum. This ratio is a policy input; the MediaTek PQ path
still tone-maps HDR10 for the panel. Automatic brightness levels and sensor
thresholds remain in the existing Moto framework resource overlay, which is
unchanged.

## Evidence

- The resolved stock `MotoFrameworkResOverlayDeviceConfigScout.apk` contains
  the `config_screenBrightnessNits` values
  `3, 10, 16, 32, 64, 82, 90, 105, 192, 412, 500, 700, 800, 1400, 1850` and
  backlight values `7, 27, 35, 49, 70, 80, 83, 90, 116, 164, 179, 209, 222,
  252, 255`. These are also the existing source arrays in
  `overlay/FrameworksResScoutDefaults/res/values/arrays.xml`.
- Stock framework resources report `zz_moto_config_hbm_transitionNits=500`,
  `zz_moto_config_hbm_extra_transitionNits=800`,
  `zz_moto_config_hbm_timeMin=60000`, `zz_moto_config_hbm_timeMax=1800000`,
  `zz_moto_config_hbm_timeWindow=86400000`, and `config_hbmThresholdLux=10000`.
  The 500 + 800 resource values describe Motorola's HBM steps; the stock
  display config XML is absent, so this does not prove Motorola's exact
  Android-native HBM endpoint.
- Live read-only sysfs reports
  `/sys/class/leds/lcd-backlight/max_brightness=16181` and current brightness
  `3392`. No HBM-named node was found under `/sys/class/leds` or the panel
  platform paths inspected. The stock 0–255 resource curve reaches its final
  backlight point at 255; no direct stock 0–255-to-16181 transfer table was
  found in the inspected sysfs nodes.
- Current build `dumpsys display` reports
  `mBacklightMaximum=1.0`, `mBrightnessRangeMaximum=1.0`, the stock curve ending
  at 1850 nits, `mHbmData=null`, and `mHdrBrightnessData=null`. The slider was
  not moved on the phone. This confirms that the current normal brightness
  policy permits reaching the final 255-equivalent point without an HBM gate;
  it does not claim the phone was physically driven to that point during this
  inspection.
- The live device's HWC desired maximum and average luminance are 500 nits,
  and MediaTek PQ reports a 490 nit HDR10 panel target. The stock resource
  curve's 1400/1850 nit labels conflict with those live panel figures. The XML
  preserves those stock curve points only behind HBM's high-lux gate; the HDR
  low-lux ratio is constrained by the 500 nit HWC target. Validate actual
  luminance after boot with a meter if a calibrated physical peak is needed.

## Schema and source

The schema and loader inspected were from LineageOS Android 17 branch
`lineage-24.0`:

- [display-device-config.xsd](https://github.com/LineageOS/android_frameworks_base/blob/lineage-24.0/services/core/xsd/display-device-config/display-device-config.xsd)
- [DisplayDeviceConfig.java](https://github.com/LineageOS/android_frameworks_base/blob/lineage-24.0/services/core/java/com/android/server/display/DisplayDeviceConfig.java)

The XSD defines `screenBrightnessMap`, `highBrightnessMode` (transition,
minimum lux, timing), `hdrBrightnessConfig` (lux-to-brightness map, debounce,
ramps, SDR/HDR ratio map), and screen brightness ramp fields. The loader
defines `display_%s.xml`, the stable-ID/ID/port priority, and product-before-
vendor partition lookup. Its transition provider interprets HBM
`transitionPoint` as normalized backlight and converts it to system
brightness, which is why the XML uses `0.700787`, not the corresponding
brightness value `0.689796`.

`xmllint --noout` accepts the XML as well formed. `xmllint --schema` could not
compile the upstream Android XSD: it uses Android-specific `xs:annotation`
attributes and generated-schema constructs rejected by libxml2. I manually
checked the XML against the XSD's element names, ordering, required fields,
numeric types, monotonic nits/backlight points, and the referenced loader
semantics. The file was not loaded on-device because that requires a reboot.

## After-boot verification plan

1. Reboot the build containing this config. Check `dumpsys display` for a
   non-null `mHbmData` with a 10,000 lux threshold, the 500 nit transition,
   and a non-null `mHdrBrightnessData`. Confirm the loaded brightness curve
   retains the stock points and the device uses `display_port_0.xml`.
2. In ordinary indoor light with automatic brightness enabled, then with the
   manual slider at maximum, record `dumpsys display` brightness state and
   `/sys/class/leds/lcd-backlight/brightness`. Confirm it remains at or below
   the 500 nit transition until HBM eligibility is met.
3. Play an HDR10 YouTube video. In `dumpsys SurfaceFlinger`, inspect the HDR
   layer dataspace, `displayBrightnessNits`, `sdrWhitePointNits`, layer
   `desiredHdrSdrRatio`, and `currentHdrSdrRatio`. Confirm HDR nits exceed the
   92 nit SDR white point and approach the configured 500 nit low-lux ceiling
   when the content requests it. Record `dumpsys display` HDR/HBM state and
   the backlight sysfs value at the same time.
4. In bright sunlight above 10,000 lux, repeat the slider and HDR checks.
   Confirm the display may cross the 500 nit transition, then track the
   configured 30 minute allowance in the 24 hour window. Check that the range
   returns below transition when lux falls or the quota expires.
5. Recheck ordinary SDR at several slider positions and automatic brightness
   transitions against the existing stock lux/nits arrays. Do not use a
   sustained max-brightness run; use a luminance meter for any claim about
   calibrated panel peak brightness.
