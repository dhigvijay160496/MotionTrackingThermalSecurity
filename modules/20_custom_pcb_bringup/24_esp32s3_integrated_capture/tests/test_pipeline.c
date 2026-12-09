/* Tests the main pipeline orchestration with mocked workers and GPIO.
 * This does not test Zephyr drivers, threads, Wi-Fi, camera or TLS. */
#include <assert.h>
#include <stdio.h>
#define main firmware_main
#include "../src/main.c"
#undef main
const struct device mock_device={0};
struct k_event pipeline_events;
static int64_t now, capture_at, wifi_at, ack_at;
static int capture_requests, wifi_requests, uploads, ack_rises, ack_falls, trigger;
static bool capture_fail, network_fail, upload_fail, busy, configured;
static uint8_t image[3]={1,2,3};
int64_t k_uptime_get(void){return now;}
uint32_t k_uptime_get_32(void){return (uint32_t)now;}
void k_msleep(int32_t ms){now+=ms;}
int k_mutex_lock(int *m,int t){(void)m;(void)t;return 0;}
int k_mutex_unlock(int *m){(void)m;return 0;}
void uart_poll_out(const struct device*d,unsigned char c){(void)d;(void)c;}
int gpio_pin_get(const struct device*d,int p){(void)d;assert(p==TRIGGER_PIN);return trigger;}
int gpio_pin_set(const struct device*d,int p,int v){(void)d;assert(p==ACK_PIN);if(v){ack_at=now;ack_rises++;}else{assert(now-ack_at==ACK_PULSE_MS);ack_falls++;}return 0;}
int capture_thread_request(void){capture_at=now;capture_requests++;return 0;}
bool capture_thread_is_busy(void){return busy || (capture_requests && now-capture_at<1500);}
int capture_thread_get_jpeg(const uint8_t **p,size_t*n){assert(!capture_thread_is_busy());*p=image;*n=sizeof(image);return 0;}
uint32_t k_event_test(struct k_event *e,uint32_t mask){(void)e;uint32_t v=0;if(capture_requests && now-capture_at>=1500)v=capture_fail?EVENT_IMAGE_FAILED:EVENT_IMAGE_READY;return v&mask;}
void network_thread_request_connect(void){assert(capture_requests==1);assert(now-capture_at>=CAMERA_HEAD_START_MS);wifi_at=now;wifi_requests++;}
bool wifi_manager_has_ip(void){return wifi_requests && !network_fail && now-wifi_at>=2000;}
bool wifi_manager_is_connected(void){return wifi_manager_has_ip();}
bool time_sync_is_ready(void){return wifi_manager_has_ip();}
void wifi_manager_get_last_event_debug(struct wifi_event_debug *i){memset(i,0,sizeof(*i));}
bool gmail_client_is_configured(void){return configured;}
bool supervisor_thread_image_email_busy(void){return busy;}
int gmail_send_camera_image(gmail_output_t out,const uint8_t*p,size_t n){(void)out;assert(wifi_manager_has_ip()&&time_sync_is_ready());assert(p==image&&n==3);uploads++;return upload_fail?-1:GMAIL_RESULT_REDIRECT;}
void diagnostic_led_set(enum diag_led_stage s){(void)s;}
static void reset(void){now=capture_at=wifi_at=ack_at=0;capture_requests=wifi_requests=uploads=ack_rises=ack_falls=trigger=0;capture_fail=network_fail=upload_fail=busy=false;configured=true;trigger_enabled=true;trigger_armed=false;}
int main(void){
 reset();assert(run_pipeline(false));assert(uploads==1&&ack_rises==0&&ack_falls==0);
 reset();trigger=1;trigger_poll();assert(capture_requests==0);trigger=0;trigger_poll();trigger=1;trigger_poll();assert(uploads==1&&ack_rises==1&&ack_falls==1);trigger_poll();assert(capture_requests==1);
 reset();capture_fail=true;assert(!run_pipeline(true));assert(!uploads&&!ack_rises);
 reset();network_fail=true;assert(!run_pipeline(true));assert(!uploads&&!ack_rises&&now>=NETWORK_WAIT_MS);
 reset();upload_fail=true;assert(!run_pipeline(true));assert(uploads==1&&!ack_rises);
 reset();busy=true;assert(!run_pipeline(true));assert(!capture_requests&&!ack_rises);
 reset();configured=false;assert(!run_pipeline(true));assert(!capture_requests&&!ack_rises);
 puts("PASS ESP32 mocked pipeline: ordering, manual no-ACK, GPIO ACK, failure, timeout, busy, config");return 0;
}
