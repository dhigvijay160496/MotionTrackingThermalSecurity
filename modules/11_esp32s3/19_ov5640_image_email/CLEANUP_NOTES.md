# Review notes for 17_wifi_image_email

## Confirmed from the uploaded ZIP

- CMake built seven source files: `main`, `wifi_manager`, `https_client`, `time_sync`, `image_data`, `image_base64`, `gmail_client`.
- `main.c` still contained commented-out startup experiments and two stale status lines (`HTTPS: Not configured yet`, `JPEG: Not loaded yet`).
- `wifi_manager.c` had duplicate `connect_params.channel` assignments, multiple diagnostic counters that were only used for status, and callback registration inside a function that could be called more than once.
- `gmail_client.c` had a duplicate JSON prefix overflow check and separate TLS/DNS/socket/send code duplicated from the HTTPS test.
- Both HTTPS clients read one `recv` packet and assumed it held the complete HTTP status line; that assumption is not guaranteed for TCP.
- Both HTTPS clients lacked explicit receive/send timeouts; `tls_transport.c` now sets I/O timeouts for test verification, retaining the existing TLS connection/handshake timeout.
- `time_sync.c` set a ready flag only upon a successful sync but previously did not clear it before a later failed re-sync.
- `image_base64.c` is unchanged because its entire output matches a reference Base64 implementation.
- `assets/test.JPG` differs in case from `tools/gmail_relay_test.ps1` (`test.jpg`); the original image is preserved to avoid Windows case-only renames.
- Unused certificates: `gts_root_r1.der` and `google_roots.pem`; the active Google CA is `gts_root_r4.der`.
- The ZIP contained no private `config/` files. The clean ZIP adds `.example.h` templates and `.gitignore`, never real tokens.

## Source refactor

- `tls_transport.c/.h` now owns TLS certificate registration, DNS, enforced SNI/hostname verification, TLS socket creation, cleanup, send-all, and fragmented HTTP status-line reception.
- `https_client.c` now only composes the GET test request and checks status 200.
- `gmail_client.c` only builds Gmail JSON requests, sends the Base64 stream, and interprets Google's HTTP redirect as a response **not as delivery confirmation**.
- `wifi_manager.c` registers network callbacks once and eliminates old debug stats.
- `main.c` consolidates command handling and reports actual readiness; it keeps the 30-second auto-start and the manual-only email action.
- `prj.conf` removes shell/log diagnostic output to restore a clean user UART, while preserving tested crypto, network and memory configuration.
- `tools/verify_assets.py` checks generated includes against original binaries.

## Validation completed on the host

- Full JPEG/DER binary-array equality checks: passed.
- C Base64 encoder compiled with `gcc -Wall -Wextra -Werror` and generated 51,008 bytes identical to Python `base64.b64encode()`.
- C source syntax checks with local minimal API stubs for the rewritten main/Wi-Fi/TLS/Gmail/HTTPS/time modules: passed. API stub checks are not a substitute for actual Zephyr compilation.

## What has not yet been tested

- Zephyr cross-compile or flashing: requires the user's Windows workspace and board.
- New I/O timeout socket options on the ESP32-S3 TLS implementation: may need adjustment if the target reports `TLS receive timeout setup failed` or `TLS send timeout setup failed`.
- Actual Gmail deliverability, after changing transport/console handling: run one manual test and inspect inbox.

## High-priority post-cleanup work, deliberately deferred

- Follow Google Apps Script's redirect to validate JSON `ok:true`, without retransmitting the POST.
- Reconnect Wi-Fi after asynchronous failures or disconnects; periodically re-sync system time; use trusted-time policy.
- Move potentially blocking network commands onto a dedicated Zephyr worker thread.
- Rotate/authenticate relay credentials as needed and plan for certificate-chain rotation.
