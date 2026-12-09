# 21 - MG24 servo-off-before-ESP32 (copy of 19)

Change vs 19: the servo (PWM, switch, regulator) is fully powered OFF after the aim settle, then a 1 s gap, then camera/ESP32 power-up. Servo and ESP32 are never powered together (fixes ESP32 brownout). The post-event recenter step (state 10) is removed; new state 11 = servo-off gap. Servo has no holding torque during capture. Build/hardware test pending; host tests could not be run here (no gcc).

Also in 21: (a) LED2 PA06 status patterns (warm-up 2 Hz, calibrating 5 Hz, dry-run 1 Hz, armed = 50 ms flash every 2 s, lockout = double flash per second, event = solid, GPIO error 10 Hz); (b) boot calibration waits THERMAL_WARMUP_MS (60 s) so the background isn't captured cold; (c) background drifts slowly (1/64 per frame) while nothing warm is detected; (d) a lockout that never clears for 120 s re-learns the scene instead of staying stuck. Compile-checked with arm-zephyr-eabi-gcc -fsyntax-only; host tests and hardware not run.

# (Original 19 notes follow)

Based on the hardware-verified 16_mg24_automatic_detection and 17b_mg24_servo_position_test source archives. No changes to ESP32-S3 firmware, board files, Zephyr drivers, or Makefile. Sensor acquisition and thermal detection thresholds from 16 are unchanged. Based on application 18, the horizontal coordinate now uses weighted COLUMN, not row, and the PWM direction is corrected for the agreed PCB front-view orientation. Main thread owns both camera and servo GPIOs.

## Build / flash (PowerShell from project root)

    make rebuild BOARD_TYPE=MTS_MG24 APP=20_custom_pcb_bringup/19_mg24_standalone
    Select-String -Path .\build\mts_mg24_19_mg24_standalone\zephyr\zephyr.map -Pattern '\b(trigger_debug|auto_debug|servo_debug|sensor_debug|aim_config|background_x4|pixel_x4)\b' -Context 1,1
    make flash BOARD_TYPE=MTS_MG24 APP=20_custom_pcb_bringup/19_mg24_standalone ALLOW_CUSTOM_FLASH=1 SWD_FREQ=25000
    make debug SWD_FREQ=25000

Use new linker addresses, never previous addresses. Read lengths in bytes. Command address is trigger_debug base + 8. At reset both domains are off; automatic empty-scene calibration and arming follow. Use `reset halt sysresetreq` then `continue`. Keep servo mechanically unloaded initially, camera connected, normal ESP boot jumpers removed, no battery/USB/solar. Do not connect a mechanical load until free movement and power stability are checked. Bench input 3.7 V; existing 300 mA limit may constrain the reported 320 mA movement transient. Check CV/CC and BAT_RAW/AON/servo rail minimum voltages; stop on sustained limiting, droop, resets, heating or stall. Do not blindly raise the limit. No powered mechanical endpoints beyond the verified range are enabled.

## Commands (trigger_debug + 8)

- 1/5/6: original manual camera regulator / switch / trigger (only mode 0, no servo).
- 3: cancel/disarm and switch both domains off immediately, PWM and trigger low. Emergency cancellation does not recenter.
- 7: calibrate 10 empty-scene thermal frames with both domains off, then dry-run detection mode. Resets auto counters, not trigger or servo counters.
- 8: arm live mode from calibrated dry-run monitoring only after a valid clear thermal sample. Repeat if rejected.

## Automatic sequence

Two consecutive thermal candidates -> latch horizontal position -> servo regulator (2 s) -> servo switch (2 s) -> bounded aim PWM (2 s settle) -> camera regulator (2 s) -> camera switch (10 s boot, 15 s boot deadline) -> 100 ms trigger -> ACK timeout 240 s. Servo holds target while camera is on; no further servo position changes during capture/upload. On ACK or failed camera attempt, camera off first, then center pulse for 2 s, then PWM low and servo switch/regulator off. Three clear frames rearm. GPIO error or 300 s servo deadline causes immediate shutdown/disarm. Existing camera 900 s safety deadline remains. ACK confirms upload response, not independent inbox delivery; verify actual email. No servo angle/position feedback: commanded angle and settle counts are not measured angle or confirmation of motion.

The camera is stationary at a latched position during each event, not continuous tracking. Sensor thread continues acquiring approximately every 2 s. The servo is kept powered at the target through upload so the camera does not drift. Actual holding current may vary with mechanical load. No motor motion commands overlap camera power, but holding current and corrections may overlap. Functional software PWM uses busy-wait high and RTOS sleep during low; this differs from standalone 17b and needs scope verification (nominal 20 ms, 1300–1700 us). Hardware PWM/energy optimization deferred. The 10 ms camera loop runs nominally every 20 ms while PWM active; verify trigger and ACK on hardware.

Mapping: final vertical PCB orientation (USB-C lower-left edge, ESP32-S3 right, AMG8833 upper-left, camera/servo top-right, all forward at center). Left/right are defined in the user's front-view drawing; clockwise is viewed from above the servo shaft. Weighted column x100 is used. Default center 318 (measured on the final PCB orientation); column increases toward drawing-right, verified on hardware. Negative horizontal means drawing-left; positive means drawing-right. Deadband +/-25. Bounded linear mapping from center to sensor column edges, with left=1300 us (clockwise), center=1500 us, right=1700 us (anticlockwise). Range is the verified unloaded range (~10/8 degrees), NOT +/-30 degrees. Actual angle, center and mounting clearance require calibration. No claim of full-room detection. 

Calibration procedure: use command 7 with an empty scene for 30 seconds, then measure weighted column and signed horizontal for hand at left, center, right (in drawing orientation). Both rails stay off in mode 1. `aim_config` preview shows the pulse the current candidate would request; it is not an output waveform. Remove the target for three clear samples between events. Set requested center to measured center column x100 and direction to 1 if column increases toward right, or 0 otherwise; use command 7 again with empty scene to apply changes. Settings are volatile across reset: after calibration update defaults in aim.h for standalone operation. Command 8 only after a valid clear frame. Standalone startup is enabled (AUTO_ARM_ON_BOOT=1). Empty scene required on startup. This candidate still needs a physical cold-start test. Command 3 disables automatic mode until a reset or commands 7 and 8.


## Debug arrays

trigger_debug (52 bytes; thirteen words): remaining camera seconds, power state (0 off/1 regulator/5 switch), command, GPIO init, first GPIO error, uptime seconds, trigger count, ACK count, trigger level, ACK level, pending, timeout count, last result (0 idle/1 pending/2 ACK/3 timeout/4 cancelled).

auto_debug (76 bytes; nineteen words): mode (0 manual/1 dry/2 live), state (0 off/1 calibration/2 monitor/3 camera regulator wait/4 camera boot/5 upload/6 lockout/7 servo regulator wait/8 servo switch wait/9 aim settle/10 center settle), calibration frames, sensor sequence, thermal valid, warm count, peak x4, row x100, col x100, horizontal x100, distance valid, mm, distance near, candidate, detection streak, clear streak, event count, ACK success count, event failure count.

servo_debug (40 bytes; ten words): state (0 off/2 regulator/4 switch), PWM enabled, commanded pulse us, nominal period us, frame count, latched horizontal x100 (signed), aim settle count, center settle count, remaining servo seconds, servo timeout count. GPIO errors shared with trigger_debug. Aim/center counts are timed command completions, not feedback.

aim_config (20 bytes; five words): requested center column x100 (50..650), requested column increases right (1=yes, 0=no), active center column x100, active direction, candidate PWM preview us. Only write first two while both domains are off; command 7 applies valid values together or retains the last valid pair. The final three words are diagnostic outputs. No persistent storage.

sensor_debug (92 bytes) and pixel_x4/background_x4 (256 bytes each) unchanged. See application 16 for layout. Debug read groups are not atomic. Use fresh map addresses after every build. 

## Host validation

    gcc -std=c99 -Wall -Wextra -Werror -Isrc tests/test_detection.c src/detection.c -o test_detection
    gcc -std=c99 -Wall -Wextra -Werror -Isrc tests/test_aim.c src/aim.c -o test_aim
    gcc -std=c99 -Wall -Wextra -Werror -Isrc -Itests/host_stubs tests/test_integration.c src/aim.c src/detection.c -o test_integration
    ./test_detection
    ./test_aim
    ./test_integration 0 -1 1
    ./test_integration 0 0 1
    ./test_integration 0 1 1
    ./test_integration 0 -1 0
    ./test_integration 0 1 0
    ./test_integration 1 -1 1
    ./test_integration 2 -1 1
    ./test_integration 0 -1 1 1
    ./test_integration 0 0 1 1
    ./test_integration 0 1 1 1
    ./test_integration 1 1 1 1
    ./test_integration 2 1 1 1

Host tests cover detection, mapping, and integration scenarios for left/center/right, reversed column direction, timeout and cancellation. The integration harness runs main.c with mocked GPIOs, sensor snapshots, time, and ACK; checks success, ACK timeout, cancellation, ordering, fixed target while camera on, power-off and rearm. It does not validate real Zephyr scheduling, electrical behavior, camera delivery, or physical position. Zephyr compilation and hardware tests are still required.

## Changes from 18b

Only firmware defaults changed: center 318 and automatic boot arming enabled. Existing pulse bounds, GPIO sequencing, detection thresholds and camera handshake unchanged. Test harness expanded to check startup without any debug commands. Actual mailbox delivery, mechanical loaded range and power stability still require independent verification.
