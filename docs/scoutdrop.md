# Scout Drop driver fallback

Each release must include the matching stock `vendor_dlkm.img` alongside the
Scout Drop image. To recover from a Wi-Fi regression, use the device's approved
flashing procedure to flash that stock image to the appropriate vendor_dlkm
slot(s), then reboot and verify Wi-Fi. Confirm the image matches the installed
ROM and follow the device's A/B and AVB procedures. Keep the stock image available
before deploying the patched image. A stock driver does not provide Scout Drop's
AWDL extensions, so the feature cannot operate until a compatible patched image
is restored. There is no property-triggered or init-time module swap.

## System extension integration

Set `SCOUT_SCOUTDROP=true` before board and product evaluation. The default is
false. The enabled build uses the private patched vendor_dlkm image, adds the
private system_ext SELinux policy and installs the app and service. The init
service is always running but idle until requested; it uses
`/dev/socket/scoutdrop` (0660, wifi:vendor_scoutdrop, AID 5002). Its defaults
are `/system_ext/etc/scoutdrop/radio.toml`, with a user override and private
state under `/data/misc/scoutdrop`. The app's system_ext permission XML must map
`local.scout.drop.permission.CONTROL` to `vendor_scoutdrop`. Authorization also
requires the daemon's peer-credential check. Send and receive data use passed
file descriptors; the daemon must not open app file paths.

The private `vendor/motorola/scout/scoutdrop/Android.bp` must define these
`cc_prebuilt_binary` modules with `system_ext_specific: true` and
`strip: { none: true }` using matching contract-v1.2 artifacts:

| Module | Stem | relative_install_path |
| --- | --- | --- |
| scoutdropd | scoutdropd | (empty) |
| scoutdrop_cli | scoutdrop | (empty) |
| scoutdrop_owlyd | owlyd | scoutdrop-tools |
| scoutdrop_owly | owly | scoutdrop-tools |
| scoutdrop_iw | iw | scoutdrop-tools |
| scoutdrop_awdl_probe | awdl_probe | scoutdrop-tools |

Provide the `ScoutDrop` app module from its source repository, including its
system_ext permission XML. Neither prebuilts nor the private driver image are
included in this device tree. Verify the actual binary dependencies are available
from system_ext/system; coredomain executables cannot use vendor-only libraries.

The CLI occupies `/system_ext/bin/scoutdrop`, so helper binaries use
`/system_ext/bin/scoutdrop-tools/`: a file and a directory cannot share the
same path. Daemon defaults and the prebuilt module paths must match this choice.
