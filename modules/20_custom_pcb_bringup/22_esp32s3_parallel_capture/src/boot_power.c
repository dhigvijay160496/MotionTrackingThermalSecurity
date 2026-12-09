/*
 * Early-boot brownout workaround for the custom PCB.
 *
 * Zephyr's ESP32-S3 simple boot calls ana_reset_config() from hardware_init(),
 * which enables the analog brownout RESET. On this PCB the 3.3 V camera/Wi-Fi
 * rail sags during ESP32 boot (camera module on the same rail), so the chip
 * resets in a loop (rst:0xf BROWNOUT_RST) before main() ever runs.
 *
 * The link option --wrap=ana_reset_config (CMakeLists.txt) routes that call
 * here. We keep the super-WDT and clock-glitch resets exactly as before and
 * leave the brownout reset DISABLED.
 *
 * This hides the symptom; it does not fix the rail. If the rail really drops
 * below the chip's operating minimum the chip may misbehave instead of
 * resetting cleanly. Fix the rail when hardware can be changed.
 */
#include <stdbool.h>

void ana_super_wdt_reset_config(bool enable);
void ana_bod_reset_config(bool enable);
void ana_clock_glitch_reset_config(bool enable);

void __wrap_ana_reset_config(void)
{
    ana_super_wdt_reset_config(true);
    ana_bod_reset_config(false);
    ana_clock_glitch_reset_config(true);
}
