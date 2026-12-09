# Unloaded servo rail and PWM scope test
Do not connect the servo for this first test. Camera power is disabled.
Find servo_debug in zephyr.map; 9 words (36 bytes): command, state, init_done, GPIO error, remaining seconds, PWM enabled, commanded pulse us, commanded period us, frame count.
Commands: 2 regulator on; wait at least 2s; 4 load switch on; wait at least 2s; 5 center PWM on; 6 PWM off; 3 power off. State 0 off, 2 regulator, 4 switch. Each enabled stage times out after 60s. Do not halt CPU while rails are on. Software PWM for unloaded scope validation only, not final timing or power design.
