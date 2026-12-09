# MG24 sensor and camera manual integration

Use with the already flashed 14b_esp32s3_email_trigger. No ESP32 changes.
Camera main loop is the verified 14a code with a lower-priority sensor thread started after GPIO initialization. Sensor read/decode functions and sensor devicetree/config are from 09. Manual power/trigger commands 1/5/6/3, 900s power timeout and 240s ACK timeout are unchanged. No automatic detection or auto-shutdown after successful ACK yet. Servo off. Sensor acquisition targets a 2s start-to-start period.

Find trigger_debug (52 bytes) and sensor_debug (92 bytes) in zephyr.map. Read sensor_debug only after acquisition_count > 0 and busy=0; repeat if acquisition_count changes while reading. Each word is 4 bytes.

sensor_debug word order: busy, acquisition_count, i2c_ready, vl53_ready, combined_valid, combined_count, frame_valid, frame_count, thermistor_x16, min_temp_x4, max_temp_x4, max_row, max_col, measurement_valid, distance_mm, range_status, valid_count, measurement_count, thermistor_error, pixel_error, fetch_error, channel_error, status_error. Signed values use two's complement. Temperatures divide by 16 (thermistor) or 4 (pixels). Range status 0 is valid. Invalid range is not necessarily a hardware fault. pixel_x4 remains separately available in map (256 bytes).

Manual test: verify sensors with camera off; command 1, wait 2s; command 5, wait 10s; command 6; wait for ACK and verify inbox; command 3. Read both debug arrays throughout. Keep UART disconnected, H6/H7 removed for normal automatic boot. Do not use old SRAM addresses.
