# ESP32-S3 14c diagnostic build

Derived from 14b_esp32s3_email_trigger in MTS_email_trigger_integration.zip.
Keep application 19_mg24_standalone unchanged. Copy the two local private config headers from your working 14b before building. Do not share them. Keep the board-verified Zephyr DVP and DMA driver changes.

LED3: GPIO40, gpio1 local pin 8, active high through R44 (1k). The LED thread does not block the capture path.

| LED pattern | Meaning |
|---|---|
| 1 flash, pause | ESP application main entered / waiting for trigger |
| 2 flashes, pause | Trigger received, Wi-Fi/IP pending |
| 3 flashes, pause | IPv4 ready, SNTP pending |
| 4 flashes, pause | Camera capture in progress |
| 5 flashes, pause | RGB565 captured, JPEG encoding/upload in progress |
| Solid ON | Upload accepted by HTTP logic (not proof of delivery) |
| Rapid continuous blink | Failure; see UART |
| OFF | Camera domain off, early boot before main, or LED/boot issue |

Fast stages can be too short for a whole blink group. Solid success may disappear quickly because MG24 cuts power when it receives the ACK. No new ACK delay, no retry or timeout changes. LED is not a hardware power indicator. UART is authoritative for sequencing.

UART0 115200 8N1, H8 pin 4 TX, pin 3 RX, pin 1 GND. For monitoring use RX only: target TX H8-4 -> C3 GPIO5 RX and common ground. Do not connect C3 TX to unpowered target, or connect the 3.3 V rails. H6/H7 open for normal boot. During programming only, use the previous verified two-way UART and download procedure with stable camera power; disconnect C3 TX before target powers down. Do not use manual UART commands during automatic events.

Expected tags: BOOT, LED_READY, TRIGGER_GPIO_READY, TRIGGER_ARMED_LOW, TRIGGER_RECEIVED, WIFI_REQUEST, WAIT_NETWORK, WIFI_IPV4_READY, SNTP_READY, CAPTURE_START, CAPTURE_DONE, JPEG_ENCODE_START, JPEG_DONE, UPLOAD_START, UPLOAD_RESPONSE_ACCEPTED, ACK_HIGH. ACK_LOW may be absent because MG24 powers down on ACK. Existing pipeline logs report errors with numeric codes and Google HTTP status. WAIT_NETWORK repeats every five seconds with association/IP/clock and last Wi-Fi event details. Capture and upload errors retain existing specific messages, followed by PIPELINE_FAILED_NO_ACK.

No new secrets are logged. Review existing output for private information before sharing. HTTP 302/303 is still only relay response acceptance, not mailbox confirmation. Preserve original 14b for rollback. The package is source only; Zephyr compilation and hardware tests must be performed on your Windows setup.
