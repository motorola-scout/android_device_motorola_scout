# Scout Drop driver fallback

Each release must include the matching stock `vendor_dlkm.img` alongside the
Scout Drop image. To recover from a Wi-Fi regression, use the device's approved
flashing procedure to flash that stock image to the appropriate vendor_dlkm
slot(s), then reboot and verify Wi-Fi. Confirm the image matches the installed
ROM and follow the device's A/B and AVB procedures. Keep the stock image available
before deploying the patched image. A stock driver does not provide Scout Drop's
AWDL extensions, so the feature cannot operate until a compatible patched image
is restored. There is no property-triggered or init-time module swap.
