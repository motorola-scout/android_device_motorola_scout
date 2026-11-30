# Anti-flicker on Motorola Edge 60 Fusion

## Design

Scout's MT6878 and CSOT NT37706 OLED use the stock Motorola display panel HAL for DC dimming. The scout vendor daemon registers the standard LineageOS AIDL v1 instance `vendor.lineage.livedisplay.IAntiFlicker/default` at init's `hal` class. This exposes the existing switch under **Settings > Display > LiveDisplay > Anti-flicker**.

- `setEnabled` looks up `com.motorola.hardware.display.panel.IDisplayPanel/default` and sends its V1 `setDcMode` transaction (code `4`) with the 32-bit mode `0` or `1`. It checks the Binder transport, AIDL status header, and Motorola's integer result. The vendor tree exposes `com.motorola.hardware.display.panel-V1-ndk` as a 64-bit Soong shared prebuilt, but ships no generated interface headers or AIDL definitions for it. The adapter uses the verified wire format through `libbinder_ndk`.
- `getEnabled` reads the read-only `panelDC` node at the resolved target of `/sys/class/drm/card0-DSI-1/panelDC`. It accepts the trimmed values `0` and `1` and reports an AIDL error on a read or parse failure.
- The daemon runs in `hal_lineage_livedisplay_scout` as a Lineage LiveDisplay HAL server and Motorola panel HAL client. The existing Motorola rules grant discovery of `hal_moto_panel_aidl_service` and Binder access to `hal_moto_panel_default`. The only added sysfs access is read-only access to the existing `vendor_sysfs_graphics` type used for `panelDC`. The Lineage service context and framework VINTF matrix already cover `IAntiFlicker/default`.

LineageParts stores `display_anti_flicker` in the active user's `LineageSettings.System`. `DisplayHardwareController` discovers `FEATURE_ANTI_FLICKER` through `LineageHardwareManager`, observes the setting, and applies the saved value on the LiveDisplay handler at boot. The upstream default is off. `LineageHardwareService` provides the legacy fallback path. The AIDL path talks directly to the vendor adapter. [LiveDisplay AIDL and sysfs service](https://github.com/LineageOS/android_hardware_lineage_interfaces/tree/lineage-24.0/livedisplay/aidl) · [Xiaomi AIDL example](https://github.com/LineageOS/android_device_xiaomi_sm6150-common/tree/lineage-24.0/livedisplay) · [Oppo HIDL example](https://github.com/LineageOS/android_device_oppo_OP4A7A/tree/lineage-18.1/livedisplay) · [Lineage SDK](https://github.com/LineageOS/android_lineage-sdk/tree/lineage-24.0) · [LineageParts preference](https://github.com/LineageOS/android_packages_apps_LineageParts/blob/lineage-24.0/res/xml/livedisplay.xml)

## Build and boot behavior

Upstream probes the Anti-flicker instance with `waitForDeclaredService` during `PHASE_BOOT_COMPLETED`. A declared service that fails to register could hold up `system_server` there. Scout's product makefile requires the included SDK patch, which changes Anti-flicker discovery to `checkService`. If the adapter is absent at that boot-time probe, LiveDisplay starts without the feature for that boot. The adapter registers before any calls to the Motorola HAL. The SDK catches AIDL errors from reads and writes. The patch also reapplies the saved preference on the LiveDisplay handler when the default display turns on.

Apply the patch from the Android source root before building the system and vendor images together.

```sh
git -C lineage-sdk am ../device/motorola/scout/patches/lineage-sdk/0001-LiveDisplay-harden-Anti-flicker-boot-and-wake.patch
```

| Files | Purpose |
| --- | --- |
| `livedisplay/Android.bp`, `livedisplay/service.cpp` | Build and register the vendor adapter |
| `livedisplay/AntiFlicker.cpp`, `livedisplay/AntiFlicker.h` | Read panel state and send Motorola DC mode requests |
| `livedisplay/vendor.lineage.livedisplay-service.scout.rc` and `.xml` | Eager init startup and the VINTF service declaration |
| `sepolicy/vendor/hal_lineage_livedisplay_scout.te`, `sepolicy/vendor/file_contexts` | Domain, executable label, panel HAL client policy and status-node access |
| `device.mk`, `patches/lineage-sdk/` | Product packaging and the required SDK boot safeguard |

## Verification

On `ZN4223RWL5` under enforcing SELinux, the Motorola HAL ran in `hal_moto_panel_default` and its service label was `hal_moto_panel_aidl_service`. The stock HAL returned a successful AIDL status and integer result `0` for both commands. Logcat recorded `DC mode = OFF` then `DC mode = ON`. The status node went `1 → 0 → 1`. After the display later entered doze, the node read `0` and remained there on wake until the ON command was sent while awake. The phone stayed on its current ROM throughout.

Both C++ files passed a host syntax check against headers generated from LineageOS 24.0's v1 AIDL. The VINTF instance matched both the upstream and installed framework matrices. The SDK patch applied to the upstream checkout, and a make check accepted the patched SDK and rejected the original lookup. A full Android build and on-device verification of the new daemon remain pending.

## After-flash test plan

1. In an enforcing scout build containing both changes, wait for boot to finish and confirm the adapter is running and registered.

   ```sh
   adb shell getprop sys.boot_completed
   adb shell getprop init.svc.vendor.livedisplay-scout
   adb shell service check vendor.lineage.livedisplay.IAntiFlicker/default
   ```

   Expect `1`, `running`, and `found`.
2. Open **Settings > Display > LiveDisplay > Anti-flicker**. Turn it off and read `panelDC` with the command below. Turn it on and repeat. Expect `0` then `1`.

   ```sh
   adb shell cat /sys/class/drm/card0-DSI-1/panelDC
   ```

3. With the switch on, reboot the test build. After boot and unlock, confirm the switch is still on and `panelDC` reads `1`. Repeat with the switch off and expect `0`, then restore the original preference.
4. With the switch on, let the display enter doze. Wake it and confirm `panelDC` returns to `1`. Repeat with the switch off and expect `0`.
5. Check logcat for `ScoutAntiFlicker`, `ScoutLiveDisplay`, `DisplayPanel`, and SELinux denials involving `hal_lineage_livedisplay_scout`. Exercise optical fingerprint unlock with Anti-flicker on and off to check that the existing panel illumination path still works.
6. In a separate test build, prevent the adapter from starting while leaving the VINTF declaration present. Verify boot completes and LiveDisplay opens with Anti-flicker unavailable.
