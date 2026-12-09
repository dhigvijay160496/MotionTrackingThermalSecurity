# 16 - MG24 automatic detection

Derived from hardware-tested application 15. No ESP32-S3 or Makefile changes.
Adafruit AMG88xx (https://github.com/adafruit/Adafruit_AMG88xx) was consulted as an independent register/encoding reference; no Arduino code was copied.

## Commands (trigger_debug + 8)
- 1/5/6: previous manual power/trigger commands, only in mode 0.
- 3: power off and disarm automatic mode.
- 7: begin 10-frame background calibration with camera OFF; then dry-run mode.
- 8: arm actual email mode only from calibrated dry-run monitoring with a recent valid clear candidate reading. Send again if rejected. Never arms on reset.

Keep the scene empty during calibration. Background is fixed until command 7 recalibration. Thermal detector is primary; distance is supporting information only. No servo control. Two consecutive qualifying samples are required (2–4 s typical sampling delay; not a guarantee of the earlier 2.5 s target). Three consecutive clear frames after an event rearm. Failed/invalid thermal frames do not count as clear. A persistent warm object must clear before another attempt. No automatic retry while target remains present. Camera auto-power shuts down after upload ACK or timeout, retaining manual 900 s safety deadline. A 10 s fixed boot delay is used; there is no explicit ready signal. 

## Debug arrays (find addresses in zephyr.map)
trigger_debug: original 13 words (52 bytes), sensor_debug: original 23 words (92 bytes), pixel_x4 and background_x4: 64 signed words each (256 bytes). auto_debug: 19 words (76 bytes):

0 mode (0 manual, 1 dry, 2 live); 1 state (0 off, 1 calibrate, 2 monitor, 3 regulator, 4 boot, 5 upload, 6 wait clear); 2 calibration frames; 3 sample sequence; 4 thermal valid; 5 warm pixel count; 6 peak delta x4; 7 weighted row x100; 8 weighted col x100; 9 horizontal x100 (270-row_x100; negative left, positive right; valid only when thermal valid and row >=0); 10 distance valid; 11 distance mm; 12 distance near (100–1000 mm); 13 candidate; 14 detection streak; 15 clear streak; 16 events (includes dry runs); 17 live success; 18 live failure.
Signed values use 32-bit two's complement. Weighted coordinate -1 means no warm pixels. Metrics may retain previous values when thermal_valid=0. Command 7 resets automatic counters. Debug arrays are not an atomic combined debugger read, but the internal detector uses a mutex-protected snapshot. 

Not compiled against Zephyr here. Host detector tests are included; hardware testing required.
