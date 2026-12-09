#ifndef DIAGNOSTIC_LED_H
#define DIAGNOSTIC_LED_H

/* One active-high LED on physical GPIO40 (gpio1 local pin 8). */
enum diag_led_stage {
    DIAG_LED_BOOT = 1,
    DIAG_LED_WIFI_WAIT = 2,
    DIAG_LED_IP_READY = 3,
    DIAG_LED_CAPTURE = 4,
    DIAG_LED_FRAME_READY = 5,
    DIAG_LED_UPLOAD_OK = 6,
    DIAG_LED_FAILURE = 7
};

int diagnostic_led_init(void);
void diagnostic_led_set(enum diag_led_stage stage);

#endif
