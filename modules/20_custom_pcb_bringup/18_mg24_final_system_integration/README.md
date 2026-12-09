# 18 - MG24 final functional system integration (bench-test build)

Based on the hardware-verified 16_mg24_automatic_detection and 17b_mg24_servo_position_test source archives. No changes to ESP32-S3 firmware, board files, Zephyr drivers, or Makefile. Sensor acquisition and detection algorithm from 16 are unchanged. New aim.c/h maps signed horizontal x100 into a bounded pulse width. Main thread owns both camera and servo GPIOs.

## Build / flash (PowerShell from project root)

    make rebuild BOARD_TYPE=MTS_MG24 APP=20_custom_pcb_bringup/18_mg24_final_system_integration
    Select-String -Path .\build\mts_mg24_18_mg24_final_system_integration\zephyr\zephyr.map -Pattern '\b(trigger_debug|auto_debug|servo_debug|sensor_debug)\b' -Context 1,1
    make flash BOARD_TYPE=MTS_MG24 APP=20_custom_pcb_bringup/18_mg24_final_system_integration ALLOW_CUSTOM_FLASH=1 SWD_FREQ=25000
    make debug SWD_FREQ=25000

Use new linker addresses, never previous addresses. Read lengths in bytes. Command address is trigger_debug base + 8. Default manual/off at reset. Use `reset halt sysresetreq` then `continue`. Keep servo mechanically unloaded initially, camera connected, normal ESP boot jumpers removed, no battery/USB/solar. Do not connect a mechanical load until free movement and power stability are checked. Bench input 3.7 V; existing 300 mA limit may constrain the reported 320 mA movement transient. Check CV/CC and BAT_RAW/AON/servo rail minimum voltages; stop on sustained limiting, droop, resets, heating or stall. Do not blindly raise the limit. No powered mechanical endpoints beyond the verified range are enabled.

## Commands (trigger_debug + 8)

- 1/5/6: original manual camera regulator / switch / trigger (only mode 0, no servo).
- 3: cancel/disarm and switch both domains off immediately, PWM and trigger low. Emergency cancellation does not recenter.
- 7: calibrate 10 empty-scene thermal frames with both domains off, then dry-run detection mode. Resets auto counters, not trigger or servo counters.
- 8: arm live mode from calibrated dry-run monitoring only after a valid clear thermal sample. Repeat if rejected.

## Automatic sequence

Two consecutive thermal candidates -> latch horizontal position -> servo regulator (2 s) -> servo switch (2 s) -> bounded aim PWM (2 s settle) -> camera regulator (2 s) -> camera switch (10 s boot, 15 s boot deadline) -> 100 ms trigger -> ACK timeout 240 s. Servo holds target while camera is on; no further servo position changes during capture/upload. On ACK or failed camera attempt, camera off first, then center pulse for 2 s, then PWM low and servo switch/regulator off. Three clear frames rearm. GPIO error or 300 s servo deadline causes immediate shutdown/disarm. Existing camera 900 s safety deadline remains. ACK confirms upload response, not independent inbox delivery; verify actual email. No servo angle/position feedback: commanded angle and settle counts are not measured angle or confirmation of motion.

The camera is stationary at a latched position during each event, not continuous tracking. Sensor thread continues acquiring approximately every 2 s. The servo is kept powered at the target through upload so the camera does not drift. Actual holding current may vary with mechanical load. No motor motion commands overlap camera power, but holding current and corrections may overlap. Functional software PWM uses busy-wait high and RTOS sleep during low; this differs from standalone 17b and needs scope verification (nominal 20 ms, 1300–1700 us). Hardware PWM/energy optimization deferred. The 10 ms camera loop runs nominally every 20 ms while PWM active; verify trigger and ACK on hardware.

Mapping: preliminary center row 2.70; horizontal x100 = 270 - weighted row x100. Negative left, positive right. Deadband +/-25; map saturation at -220/+140 from measured left/right examples; left=1700, right=1300 assuming clockwise points right viewed from above the vertical shaft. Verify mechanical direction on the actual mount. If reversed set AIM_RIGHT_DECREASES_PULSE to 0 in aim.h and rebuild. Initial pulse bounds 1300–1700 are the verified unloaded range (~8/10 degrees), NOT +/-30 degrees. Expand only after mechanical, wiring, and power calibration. Standalone startup can be enabled by setting AUTO_ARM_ON_BOOT to 1 in main.c after hardware verification; it calibrates on boot and arms after a clear valid reading. Empty scene required at boot; not enabled in this test build.

## Debug arrays

trigger_debug (52 bytes; thirteen words): remaining camera seconds, power state (0 off/1 regulator/5 switch), command, GPIO init, first GPIO error, uptime seconds, trigger count, ACK count, trigger level, ACK level, pending, timeout count, last result (0 idle/1 pending/2 ACK/3 timeout/4 cancelled).

auto_debug (76 bytes; nineteen words): mode (0 manual/1 dry/2 live), state (0 off/1 calibration/2 monitor/3 camera regulator wait/4 camera boot/5 upload/6 lockout/7 servo regulator wait/8 servo switch wait/9 aim settle/10 center settle), calibration frames, sensor sequence, thermal valid, warm count, peak x4, row x100, col x100, horizontal x100, distance valid, mm, distance near, candidate, detection streak, clear streak, event count, ACK success count, event failure count.

servo_debug (40 bytes; ten words): state (0 off/2 regulator/4 switch), PWM enabled, commanded pulse us, nominal period us, frame count, latched horizontal x100 (signed), aim settle count, center settle count, remaining servo seconds, servo timeout count. GPIO errors shared with trigger_debug. Aim/center counts are timed command completions, not feedback.

sensor_debug (92 bytes) and pixel_x4/background_x4 (256 bytes each) unchanged. See application 16 for layout. Debug read groups are not atomic. Use fresh map addresses after every build. 

## Host validation

    gcc -std=c99 -Wall -Wextra -Werror -Isrc tests/test_detection.c src/detection.c -o test_detection
    gcc -std=c99 -Wall -Wextra -Werror -Isrc tests/test_aim.c src/aim.c -o test_aim
    gcc -std=c99 -Wall -Wextra -Werror -Isrc -Itests/host_stubs tests/test_integration.c src/aim.c src/detection.c -o test_integration
    ./test_detection
    ./test_aim
    ./test_integration 0
    ./test_integration 1
    ./test_integration 2

All five host invocations passed during packaging. The integration harness runs main.c with mocked GPIOs, sensor snapshots, time, and ACK; checks success, ACK timeout, cancellation, ordering, fixed target while camera on, power-off and rearm. It does not validate real Zephyr scheduling, electrical behavior, camera delivery, or physical position. Zephyr compilation and hardware tests are still required.
