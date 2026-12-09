#include <zephyr/kernel.h>
#include <zephyr/net/sntp.h>
#include <zephyr/sys/clock.h>

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "time_sync.h"

#define NTP_SERVER     "pool.ntp.org"
#define NTP_TIMEOUT_MS 5000

static bool time_ready = false;

bool time_sync_is_ready(void)
{
    return time_ready;
}

int time_sync_now(time_output_callback_t output)
{
    struct sntp_time ntp_time;
    struct timespec system_time;
    struct tm utc_time;
    char message[100];
    int result;

    time_ready = false;

    result = sntp_simple(NTP_SERVER, NTP_TIMEOUT_MS, &ntp_time);
    if (result != 0) {
        snprintf(message, sizeof(message), "SNTP request failed: %d\n", result);
        output(message);
        return result;
    }

    if (ntp_time.seconds < 1577836800ULL || ntp_time.seconds > 4102444800ULL) {
        output("ERROR: Invalid time received.\n");
        return -EINVAL;
    }

    system_time.tv_sec = (time_t)ntp_time.seconds;
    system_time.tv_nsec = (long)(((uint64_t)ntp_time.fraction * 1000000000ULL) >> 32);

    result = sys_clock_settime(SYS_CLOCK_REALTIME, &system_time);
    if (result != 0) {
        output("ERROR: Unable to set system clock.\n");
        return result;
    }

    result = sys_clock_gettime(SYS_CLOCK_REALTIME, &system_time);
    if (result != 0) {
        output("ERROR: Unable to read system clock.\n");
        return result;
    }

    if (gmtime_r(&system_time.tv_sec, &utc_time) == NULL) {
        output("ERROR: Unable to format UTC time.\n");
        return -EINVAL;
    }

    time_t library_time = time(NULL);
    if (library_time == (time_t)-1 ||
        library_time < system_time.tv_sec - 5 ||
        library_time > system_time.tv_sec + 5) {
        output("ERROR: C library time does not match system clock.\n");
        return -EIO;
    }

    time_ready = true;

    snprintf(
        message,
        sizeof(message),
        "UTC Time: %04d-%02d-%02d %02d:%02d:%02d\n",
        utc_time.tm_year + 1900,
        utc_time.tm_mon + 1,
        utc_time.tm_mday,
        utc_time.tm_hour,
        utc_time.tm_min,
        utc_time.tm_sec
    );
    output(message);

    return 0;
}