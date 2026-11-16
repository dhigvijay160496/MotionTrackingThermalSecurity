# Project 19 — DRAM overflow repair

The previous JPEG integration patch added a 65536-byte static array in
`src/camera_jpeg.c`. With existing Wi-Fi/TLS and 81920-byte camera buffer pool,
this exceeded internal DRAM by 45164 bytes at link time.

This patch removes the separate static 64 KiB JPEG array. After receiving
two complete camera buffers and stopping DMA, it keeps the second RGB565
frame intact and reuses the FIRST (otherwise unused) DMA buffer as JPEG
output storage. Source and destination never overlap. No changes to
`prj.conf`, `app.overlay`, Wi-Fi credentials, Gmail configuration, or Zephyr
video driver. The JPEG writer now accepts output buffer and capacity and
returns -ENOSPC if a particularly detailed image cannot fit 38400 bytes.

## Install (PowerShell in repository root)

    $app = "modules\11_esp32s3\19_ov5640_image_email"
    Copy-Item "$app\src" "$app\src_before_dram_fix" -Recurse
    Expand-Archive -Path ".\project19_dram_fix.zip" -DestinationPath "$app" -Force

The ZIP contains src/camera_capture.c, src/camera_capture.h,
src/camera_jpeg.c, src/camera_jpeg.h, src/main.c and this file only.

Build with:

    make rebuild APP=11_esp32s3/19_ov5640_image_email BOARD_TYPE=ESP32S3

Only flash after the linker and final build succeed.
