/* Public HIDD callbacks are intercepted before esp_hid discards SEND_REPORT.
 * These events measure submission to lower layers, never host/game receipt. */
#include "latency_trace.h"
#include "esp_hidd_api.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdarg.h>
#include "esp_log.h"
#include <stdlib.h>
#include <string.h>
#ifdef CONFIG_BRIDGE_LATENCY_TRACE
#define CAP 512
#define SAMPLES 1024
typedef struct { int64_t at; uint32_t value; unsigned kind; } event_t;
static event_t ring[CAP];
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static unsigned head, tail, lost;
static char log_ring[32][192];
static unsigned log_head, log_tail, log_lost;
/* Copy formatted text, never retain a callback-owned va_list or pointer. */
static int defer_log(const char *fmt, va_list args) {
    char text[192];int n=vsnprintf(text,sizeof(text),fmt,args);
    portENTER_CRITICAL(&mux);
    unsigned next=(log_head+1)%32;
    if(next==log_tail)log_lost++;
    else {memcpy(log_ring[log_head],text,sizeof(text));log_head=next;}
    portEXIT_CRITICAL(&mux);
    return n;
}

void trace_event(unsigned kind, int64_t at, uint32_t value)
{
    portENTER_CRITICAL(&mux);
    unsigned next = (head + 1) % CAP;
    if (next == tail) lost++;
    else { ring[head] = (event_t){at, value, kind}; head = next; }
    portEXIT_CRITICAL(&mux);
}
static int cmp(const void *a, const void *b) {
    uint32_t x=*(const uint32_t *)a, y=*(const uint32_t *)b;
    return (x>y)-(x<y);
}
typedef struct {uint32_t v[SAMPLES], n, overflow, max; uint64_t sum;} stats_t;
static stats_t stats[4];
static void sample(unsigned m, int64_t v) {
    if(v<0) return;
    stats_t *s=&stats[m]; uint32_t u=v>UINT32_MAX?UINT32_MAX:(uint32_t)v;
    s->sum+=u; if(u>s->max)s->max=u;
    if(s->n<SAMPLES)s->v[s->n++]=u; else s->overflow++;
}
static void worker(void *arg) {
    (void)arg;
    int64_t source=0, previous=0, last_handoff=0, deadline=esp_timer_get_time()+5000000;
    static int64_t pending[CAP]; unsigned ph=0, pt=0, inflight=0;
    unsigned congested=0, stalls=0, ambiguous=0, failures=0;
    for(;;) {
        char log_text[192]; bool log_have;
        portENTER_CRITICAL(&mux);
        log_have=log_tail!=log_head;
        if(log_have){memcpy(log_text,log_ring[log_tail],sizeof(log_text));log_tail=(log_tail+1)%32;}
        unsigned log_dropped=log_lost;log_lost=0;
        portEXIT_CRITICAL(&mux);
        if(log_have)fputs(log_text,stdout);
        if(log_dropped)printf("TRACE log_lost=%u\n",log_dropped);
        event_t e; bool have;
        portENTER_CRITICAL(&mux);
        have=tail!=head;
        if(have) {e=ring[tail];tail=(tail+1)%CAP;}
        unsigned dropped=lost; lost=0;
        portEXIT_CRITICAL(&mux);
        if(dropped) {
            printf("TRACE lost=%u correlation invalidated\n",dropped);
            source=previous=last_handoff=0;ph=pt=inflight=0;ambiguous=1;
        }
        if(have) {
            if(e.kind==TRACE_SOURCE) source=e.at;
            if(e.kind==TRACE_SEND) {
                if(source) sample(0,e.at-source);
                if(previous) {sample(2,e.at-previous);if(e.at-previous>100000)stalls++;}
                previous=e.at;
                if(inflight)ambiguous=1; /* no report transaction token in API */
                if((ph+1)%CAP!=pt) {pending[ph]=e.at;ph=(ph+1)%CAP;inflight++;}
                else ambiguous=1;
            }
            if(e.kind==TRACE_FAILURE || (e.kind==TRACE_DONE && e.value))failures++;
            if(e.kind==TRACE_FAILURE)ambiguous=1;
            if(e.kind==TRACE_DONE || e.kind==TRACE_FAILURE) {
                if(pt!=ph) {if(!ambiguous && e.kind==TRACE_DONE)sample(1,e.at-pending[pt]);pt=(pt+1)%CAP;if(inflight)inflight--;}
            }
            if(e.kind==TRACE_HANDOFF) {if(last_handoff)sample(3,e.at-last_handoff);last_handoff=e.at;}
            if(e.kind==TRACE_CONGESTION)congested=e.value;
            if(e.kind==TRACE_OPEN || e.kind==TRACE_CLOSE) {source=previous=last_handoff=0;ph=pt=inflight=0;ambiguous=0;}
#if CONFIG_BRIDGE_LATENCY_RAW_EVENTS
            printf("TRACE raw t=%lld kind=%u value=%lu inflight=%u congestion=%u\n",
                   (long long)e.at,e.kind,(unsigned long)e.value,inflight,congested);
#endif
            /* RX/SOURCE/SEND are counted via statistics to avoid serial flooding. */
            if(e.kind!=TRACE_RX && e.kind!=TRACE_SOURCE && e.kind!=TRACE_SEND && e.kind!=TRACE_DONE && e.kind!=TRACE_HANDOFF)
                printf("TRACE t=%lld kind=%u value=%lu inflight=%u congestion=%u\n",(long long)e.at,e.kind,(unsigned long)e.value,inflight,congested);
        } else vTaskDelay(pdMS_TO_TICKS(10));
        if(esp_timer_get_time()>=deadline) {
            static const char *names[]={"a->b","b->c SEND_REPORT","send cadence","L2CAP handoff cadence"};
            for(unsigned m=0;m<4;m++) {
                stats_t *s=&stats[m];qsort(s->v,s->n,sizeof(uint32_t),cmp);
                unsigned n=s->n;
                printf("TRACE %s us n=%u mean=%llu p95=%lu p99=%lu max=%lu overflow=%u\n",names[m],n,
                    (unsigned long long)((n+s->overflow)?s->sum/(n+s->overflow):0),
                    (unsigned long)(n?s->v[(n*95+99)/100-1]:0),(unsigned long)(n?s->v[(n*99+99)/100-1]:0),
                    (unsigned long)s->max,(unsigned)s->overflow);
                memset(s,0,sizeof(*s));
            }
            printf("TRACE stalls_gt100ms=%u inflight=%u congestion=%u ambiguous=%u failures=%u\n",stalls,inflight,congested,ambiguous,failures);
            stalls=failures=0;deadline=esp_timer_get_time()+5000000;
        }
    }
}
void trace_init(void) {
    if(xTaskCreatePinnedToCore(worker,"lat_trace",4096,NULL,1,NULL,1)==pdPASS)
        esp_log_set_vprintf(defer_log);
    else
        printf("TRACE task creation failed; statistics unavailable\n");
}
#else
void trace_init(void) {}
#endif
extern esp_err_t __real_esp_bt_hid_device_register_callback(esp_hd_cb_t cb);
extern esp_err_t __real_esp_bt_hid_device_send_report(esp_hidd_report_type_t,uint8_t,uint16_t,uint8_t *);
extern esp_err_t __real_esp_bt_hid_device_register_app(esp_hidd_app_param_t *,esp_hidd_qos_param_t *,esp_hidd_qos_param_t *);
#if CONFIG_BRIDGE_LATENCY_TRACE
static esp_hd_cb_t original;
static void callback(esp_hidd_cb_event_t event, esp_hidd_cb_param_t *p) {
    int64_t now=esp_timer_get_time();
    switch(event) {
    case ESP_HIDD_SEND_REPORT_EVT:
        if(p->send_report.report_type==ESP_HIDD_REPORT_TYPE_INPUT && p->send_report.report_id==1)
            trace_event(TRACE_DONE,now,(p->send_report.status<<8)|p->send_report.reason);
        break;
    case ESP_HIDD_OPEN_EVT: trace_event(TRACE_OPEN,now,p->open.status);break;
    case ESP_HIDD_CLOSE_EVT: trace_event(TRACE_CLOSE,now,p->close.status);break;
    case ESP_HIDD_GET_REPORT_EVT: trace_event(TRACE_GET,now,p->get_report.report_id);break;
    case ESP_HIDD_SET_REPORT_EVT: trace_event(TRACE_SET,now,(p->set_report.len<<8)|p->set_report.report_id);break;
    case ESP_HIDD_REGISTER_APP_EVT:trace_event(TRACE_REGISTER,now,p->register_app.status);break;
    default:break;
    }
    if(original)original(event,p);
}
#endif
esp_err_t __wrap_esp_bt_hid_device_register_callback(esp_hd_cb_t cb) {
#if CONFIG_BRIDGE_LATENCY_TRACE
    original=cb;return __real_esp_bt_hid_device_register_callback(callback);
#else
    return __real_esp_bt_hid_device_register_callback(cb);
#endif
}
esp_err_t __wrap_esp_bt_hid_device_send_report(esp_hidd_report_type_t type,uint8_t id,uint16_t len,uint8_t *data) {
    bool input=(type==ESP_HIDD_REPORT_TYPE_INPUT ||
                type==ESP_HIDD_REPORT_TYPE_INTRDATA) && id==1;
    if(input)trace_event(TRACE_SEND,esp_timer_get_time(),id);
    esp_err_t err=__real_esp_bt_hid_device_send_report(type,id,len,data);
    if(input && err!=ESP_OK)trace_event(TRACE_FAILURE,esp_timer_get_time(),err);
    return err;
}
esp_err_t __wrap_esp_bt_hid_device_register_app(esp_hidd_app_param_t *app,esp_hidd_qos_param_t *in,esp_hidd_qos_param_t *out) {
#if CONFIG_BRIDGE_EXP_QOS
    if (!out) return __real_esp_bt_hid_device_register_app(app,in,out);
    esp_hidd_qos_param_t changed=*out;
    changed.access_latency=CONFIG_BRIDGE_EXP_QOS_LATENCY;
    changed.token_rate=CONFIG_BRIDGE_EXP_QOS_RATE;
    out=&changed;
#endif
    if(out) {
        trace_event(TRACE_QOS_LATENCY,esp_timer_get_time(),out->access_latency);
        trace_event(TRACE_QOS_RATE,esp_timer_get_time(),out->token_rate);
    }
    esp_err_t err=__real_esp_bt_hid_device_register_app(app,in,out);
    trace_event(TRACE_REGISTER_RETURN,esp_timer_get_time(),(uint32_t)err);
    return err;
}
