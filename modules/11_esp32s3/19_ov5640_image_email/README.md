# ESP32-S3 Wi-Fi JPEG Email — cleanup review

Board: `esp32s3_devkitc/esp32s3/procpu` — Zephyr 4.5.0-rc1.

## What is working in the original board-tested release

- UART commands `help`, `status`, `ping`, `connect`, `dns`, `https`, `time`, `image`, `base64`, `gmail`, `gmailimage`
- Automatic Wi-Fi request 30 seconds after boot (manual `connect` may start earlier)
- DHCP; automatic SNTP after DHCP; certificate-date checking
- TLS 1.2 with required peer/hostname verification
- Stored 38,256-byte JPEG encoded into 51,008 Base64 characters in 1 KB blocks
- Google Apps Script HTTPS POST; a `302` is normal for its response; receipt verified separately in Gmail

## Cleaned version: changed boundaries

- `tls_transport.c`: certificate registration, hostname verification, DNS, I/O timeouts, complete socket writes, first HTTP status line
- `https_client.c`: HTTPS GET test only
- `gmail_client.c`: Gmail-specific JSON framing and streaming of the JPEG encoder's blocks
- `main.c`: responsive UART commands, concise meaningful status, auto Wi-Fi and SNTP
- `wifi_manager.c`: one-time callback registration; shorter state tracking
- `image_base64.c`: intentionally unchanged (already independently validated)
- `time_sync.c`: clears its readiness flag before a fresh SNTP attempt

## Local configuration (secrets never enter Git)

The ZIP deliberately does NOT include private `wifi_config.h` or `gmail_config.h`.
Copy the examples to the same names without `.example` and fill with the tested values.

```powershell
Copy-Item config/wifi_config.example.h config/wifi_config.h
Copy-Item config/gmail_config.example.h config/gmail_config.h
```

**If real private headers already exist in your working repo, do not overwrite them.**
Use `git check-ignore` and `git ls-files` to ensure both headers are ignored and untracked.
The HTTPS token is compiled into firmware; possession of the firmware or the script URL plus token may permit spoofed alerts.

## Build and flash (run from repository root)

```powershell
make rebuild APP=11_esp32s3/17_wifi_image_email BOARD_TYPE=ESP32S3
make flash APP=11_esp32s3/17_wifi_image_email BOARD_TYPE=ESP32S3 COM_PORT=COM9
make monitor BOARD_TYPE=ESP32S3 COM_PORT=COM9
```

## Test progression

1. After reboot: `status`, wait for DHCP and automatic SNTP, `status` again.
2. `ping`, `dns`, `image`, `base64`, `https`.
3. `gmail` (plain test) followed by `gmailimage` (stored JPEG), **only after checking inbox between actions**.

Do not auto-email on every reset. If the HTTPS response is ambiguous, check Gmail and Apps Script Executions **before retrying** to avoid duplicates.

## Known limitations — future engineering tasks

- The Google Apps Script HTTP `302` confirms a redirect, **not** the JSON `ok:true` result or final delivery. The cleaned implementation deliberately does not follow it; only the inbox test confirms delivery. A secure, bounded, cross-host response-fetch implementation is a future task.
- The 30-second delay is a proven workaround, not a derived Wi-Fi initialization requirement.
- A Wi-Fi request that fails synchronously is rescheduled, but a later disconnect or asynchronous association failure is not automatically recovered yet.
- Auto SNTP is attempted once per boot. On failure the manual `time` command retries. SNTP is unauthenticated and time freshness is not periodically enforced; improve this for deployed products.
- GTS Root R4 was sufficient for the observed Google chain; Google can rotate chains. Trust-store maintenance is needed.
- TLS operations and SNTP still run in the main UART command thread; they are bounded by timeouts but block command handling during an active request. A worker thread with queue is a future step.
- Included `assets/test.JPG` is the development image; OV5640 capture is not integrated.
- HTTPS requires the clock to be synchronized and certificate checks to pass; do not disable them to work around failures.
- Private Wi-Fi password and Gmail relay token must stay out of Git, logs and support screenshots. Rotate the token if inadvertently disclosed.

## Asset verification

`tools/verify_assets.py` checks the generated C arrays byte-for-byte against their binary source files, checks JPEG markers, and compares Base64 length and edges.

The cleaned ZIP is **source-reviewed and host-checked, not Zephyr-built or hardware-verified**. Keep your working Git commit available as rollback until COM9 regression passes.
