# Project 19 - OV5640 real JPEG to Gmail integration

This is a **patch archive**, not a replacement for your entire Zephyr project.
It contains only `src/` updates and `CMakeLists.txt`. It does not contain,
replace, or require sharing `wifi_config.h` or `gmail_config.h`.

## What this patch does

- Adds `gmailreal` command to main UART CLI (COM9).
- Uses the existing OV5640 160x120 RGB565 capture and 1.5-second AEC/AGC warm-up.
- Takes the **second completed DMA buffer** (the one already used for your verified BMP images).
- Converts little-endian RGB565 to a baseline JPEG using a standalone C encoder.
- Streams JPEG Base64 through the **existing** TLS client to the same Google Apps Script `jpeg_base64` JSON field.
- Preserves `gmailimage` and `gmail` commands, and does not change the Gmail scripts, Wi-Fi configuration, overlay, or modified DVP driver.
- Suppresses 1,200 lines of raw UART dump during `gmailreal`, but preserves the diagnostic `camcapture` command.
- Requires a reset for a second camera capture, consistent with the current one-capture-per-boot diagnostic.

## Installation (PowerShell, project repo root)

1. Close the UART monitor (Ctrl+]). Back up your current project folder and your modified DVP driver. Example:

   ```powershell
   $app = 'modules\11_esp32s3\19_ov5640_image_email'
   Copy-Item $app "${app}_before_gmailreal" -Recurse
   Copy-Item '..\zephyr\drivers\video\video_esp32_dvp.c' '..\zephyr\drivers\video\video_esp32_dvp.c.gmailreal_backup'
   ```

2. Place `project19_gmailreal_patch.zip` at the repo root, then run:

   ```powershell
   Expand-Archive -Path '.\project19_gmailreal_patch.zip' -DestinationPath $app -Force
   ```

3. Rebuild, flash, then run COM9 monitor:

   ```powershell
   make rebuild APP=11_esp32s3/19_ov5640_image_email BOARD_TYPE=ESP32S3
   make flash APP=11_esp32s3/19_ov5640_image_email BOARD_TYPE=ESP32S3 COM_PORT=COM9
   make monitor BOARD_TYPE=ESP32S3 COM_PORT=COM9
   ```

4. On the ESP32S3 serial prompt, wait for Wi-Fi and SNTP readiness:

   ```text
   status
   camdev
   gmailreal
   ```

   Do not run `camcapture` before `gmailreal` in the same boot. The current camera diagnostic captures only once per reset.

## Expected output

```text
[RealEmail] Capturing OV5640 photograph...
[AEC] Warm-up completed.
[Capture] Frame received!
[RealEmail] Actual JPEG encoded: ... bytes
[RealEmail] Starting HTTPS Gmail upload...
Streaming JPEG Base64 data...
JPEG data transmitted successfully.
Gmail POST request sent.
Google HTTP status: 302
[RealEmail] Google acknowledged via redirect. Check inbox and attachment before retrying.
```

**HTTP 302 is not delivery confirmation.** Check the recipient's Gmail inbox and verify that the attachment contains the image you just pointed the camera at. Do not immediately retry after a 302 or you may send duplicate messages.

## Notes about validation

The JPEG encoder was compiled with a desktop C compiler and tested with one of your actual 160x120 RGB565 BMP captures. Pillow decoded the result at 160x120; pixel channel mean absolute errors were approximately 3.6 red / 2.8 green / 4.5 blue (lossy JPEG). A randomized image also decoded successfully. The Gmail JSON/HTTP streaming function passed a desktop mock transport check, including exact Content-Length and Base64 round trip. **The full Zephyr/ESP32-S3 build and live email send still require your board**; neither can be verified from this archive alone.
