
# Module 06.3 - I2C Scanner Investigation

## Objective
Test I2C device discovery on the EFR32MG24 using Zephyr RTOS.

## Hardware
- Board: BRD4187C
- Controller: I2C0
- Sensor address: 0x40
- I2C frequency: 100 kHz

## Test Results
- Zero-length I2C writes returned -116.
- The known sensor at 0x40 also failed address-only probing.
- Direct I2C write/read transactions succeeded.
- User Register 1 returned 0x3A repeatedly.

## Root Cause
The Silicon Labs HAL function sl_i2c_leader_send_blocking()
rejects transfers when tx_len is zero.

It returns SL_STATUS_INVALID_PARAMETER.

The Zephyr Silicon Labs I2C driver maps this nonzero HAL
result to -ETIMEDOUT (-116).

## Conclusion
Address-only scanning is not supported through this
zero-length write path in the installed driver.

Normal I2C sensor communication was verified successfully.

No hardware or Zephyr driver modifications were made.
