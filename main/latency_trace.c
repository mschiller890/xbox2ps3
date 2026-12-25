/* Public HIDD callbacks are intercepted before esp_hid discards SEND_REPORT.
 * These events measure submission to lower layers, never host/game receipt. */
#include "latency_trace.h"
#include "diagnostics.h"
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
/* Quiet mode must cover trace stdout too, not only ESP_LOG. */
static int trace_printf(const char *format, ...)
{
    if (diag_is_quiet()) return 0;
    va_list args;
    va_start(args, format);
    int result = vprintf(format, args);
    va_end(args);
    return result;
}
#define CAP 512
#define SAMPLES 1024
#define TAG_WORDS ((SAMPLES + 7) / 8)
enum { TAG_STICK, TAG_BUTTON, TAG_OTHER, TAG_COUNT };
typedef struct {
    int64_t at; uint32_t value; uint32_t sticks; uint32_t buttons; unsigned kind;
} event_t;
static event_t ring[CAP];
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static unsigned head, tail, lost;
static char log_ring[32][192];
static unsigned log_head, log_tail, log_lost;
#if CONFIG_BRIDGE_LATENCY_STICK_LOG
#define STICK_CAP 256
#define STICK_PRINT_MAX 64
typedef struct {
    int64_t at;
    int64_t received_us;
    uint8_t lx, ly, rx, ry;
    uint8_t sent;
} stick_t;
static stick_t stick_ring[STICK_CAP];
static portMUX_TYPE stick_mux = portMUX_INITIALIZER_UNLOCKED;
static unsigned stick_head, stick_tail, stick_count;
static uint32_t stick_dropped, stick_mismatch;
void trace_stick_sample(int64_t at, int64_t received_us,
                        uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry,
                        uint8_t sent)
{
    stick_t rec = {at, received_us, lx, ly, rx, ry, sent};
    portENTER_CRITICAL(&stick_mux);
    if (stick_count == STICK_CAP) {
        stick_dropped++;
    } else {
        stick_ring[stick_head] = rec;
        stick_head = (stick_head + 1) % STICK_CAP;
        stick_count++;
    }
    portEXIT_CRITICAL(&stick_mux);
}
void trace_stick_mark_sent(int64_t at)
{
    portENTER_CRITICAL(&stick_mux);
    bool matched = false;
    if (stick_count) {
        unsigned last = (stick_head + STICK_CAP - 1) % STICK_CAP;
        if (stick_ring[last].at == at) {
            stick_ring[last].sent = 1;
            matched = true;
        }
    }
    if (!matched) stick_mismatch++;
    portEXIT_CRITICAL(&stick_mux);
}
#endif
#if CONFIG_BRIDGE_LATENCY_LOG_DEFER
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
#endif

void trace_event(unsigned kind, int64_t at, uint32_t value)
{
    portENTER_CRITICAL(&mux);
    unsigned next = (head + 1) % CAP;
    if (next == tail) lost++;
    else { ring[head] = (event_t){at, value, 0, 0, kind}; head = next; }
    portEXIT_CRITICAL(&mux);
}
/* Read-only snapshot of the outgoing wire payload; classification is done in
 * the worker. data[0..] is report byte 1 onward (report ID is passed in value). */
void trace_send_event(int64_t at, uint32_t value, const uint8_t *data, size_t len)
{
    event_t e = {at, value, 0, 0, TRACE_SEND};
    if (data && len >= 9) {
        e.sticks = (uint32_t)data[5] | ((uint32_t)data[6] << 8) |
                   ((uint32_t)data[7] << 16) | ((uint32_t)data[8] << 24);
        e.buttons = (uint32_t)data[1] | ((uint32_t)data[2] << 8) |
                    ((uint32_t)data[3] << 16) | ((uint32_t)data[4] << 24);
    }
    portENTER_CRITICAL(&mux);
    unsigned next = (head + 1) % CAP;
    if (next == tail) lost++;
    else { ring[head] = e; head = next; }
    portEXIT_CRITICAL(&mux);
}
static int cmp(const void *a, const void *b) {
    uint32_t x=*(const uint32_t *)a, y=*(const uint32_t *)b;
    return (x>y)-(x<y);
}
enum { POP_LONE, POP_STREAM, POP_COUNT };
typedef struct {int64_t at; unsigned population; unsigned tag;} pending_t;
typedef struct {uint32_t v[SAMPLES], n, overflow, max; uint64_t sum;} stats_t;
typedef struct {
    stats_t metric[POP_COUNT][4];
    unsigned stalls, failures, dropped_sends, congested, ambiguous;
} window_t;
typedef struct {
    uint16_t sample_tag[POP_COUNT][4][TAG_WORDS];
    uint64_t sum[POP_COUNT][4][TAG_COUNT];
    uint32_t max[POP_COUNT][4][TAG_COUNT];
    uint32_t overflow[POP_COUNT][4][TAG_COUNT];
} tag_window_t;
static window_t window;
static tag_window_t tag_window;
static uint32_t tag_scratch[SAMPLES];
static void set_sample_tag(unsigned p, unsigned m, unsigned i, unsigned tag) {
    unsigned bit = i * 2, shift = bit & 15;
    uint16_t *w = &tag_window.sample_tag[p][m][bit >> 4];
    *w = (uint16_t)((*w & ~(uint16_t)(3u << shift)) | ((uint16_t)tag << shift));
}
static unsigned get_sample_tag(unsigned p, unsigned m, unsigned i) {
    unsigned bit = i * 2;
    return (tag_window.sample_tag[p][m][bit >> 4] >> (bit & 15)) & 3u;
}
static unsigned classify_report(const event_t *e, bool *have_prev,
                                uint32_t *prev_sticks, uint32_t *prev_buttons) {
    unsigned tag = TAG_OTHER;
    if (*have_prev) {
        if (e->sticks != *prev_sticks) tag = TAG_STICK;
        else if (e->buttons != *prev_buttons) tag = TAG_BUTTON;
    }
    *have_prev = true;
    *prev_sticks = e->sticks;
    *prev_buttons = e->buttons;
    return tag;
}
static void sample(unsigned population, unsigned metric, int64_t v, unsigned tag) {
    if(v<0) return;
    if(tag>=TAG_COUNT) tag=TAG_OTHER;
    stats_t *s=&window.metric[population][metric];
    uint32_t u=v>UINT32_MAX?UINT32_MAX:(uint32_t)v;
    s->sum+=u; if(u>s->max)s->max=u;
    if(s->n<SAMPLES) {
        set_sample_tag(population,metric,s->n,tag);
        s->v[s->n++]=u;
    } else {
        s->overflow++;
        tag_window.overflow[population][metric][tag]++;
    }
    tag_window.sum[population][metric][tag]+=u;
    if(u>tag_window.max[population][metric][tag])
        tag_window.max[population][metric][tag]=u;
}
static void worker(void *arg) {
    (void)arg;
    int64_t source=0, previous=0, last_handoff=0, deadline=esp_timer_get_time()+5000000;
    static pending_t pending[CAP]; unsigned ph=0, pt=0, inflight=0;
    unsigned last_population=POP_LONE, last_tag=TAG_OTHER;
    bool have_prev=false; uint32_t prev_sticks=0, prev_buttons=0;
#if CONFIG_BRIDGE_LATENCY_STICK_LOG
    unsigned stick_printed=0;
#endif
    for(;;) {
        char log_text[192]; bool log_have;
        portENTER_CRITICAL(&mux);
        log_have=log_tail!=log_head;
        if(log_have){memcpy(log_text,log_ring[log_tail],sizeof(log_text));log_tail=(log_tail+1)%32;}
        unsigned log_dropped=log_lost;log_lost=0;
        portEXIT_CRITICAL(&mux);
        if(log_have && !diag_is_quiet())fputs(log_text,stdout);
        if(log_dropped)trace_printf("TRACE log_lost=%u\n",log_dropped);
#if CONFIG_BRIDGE_LATENCY_STICK_LOG
        stick_t stick; bool have_stick;
        portENTER_CRITICAL(&stick_mux);
        have_stick=stick_count!=0;
        if(have_stick) {
            stick=stick_ring[stick_tail];
            stick_tail=(stick_tail+1)%STICK_CAP;
            stick_count--;
        }
        portEXIT_CRITICAL(&stick_mux);
        if(have_stick) {
            if(stick_printed<STICK_PRINT_MAX) {
                trace_printf("TRACE stick t=%lld lx=%u ly=%u rx=%u ry=%u sent=%u recv=%lld\n",
                       (long long)stick.at,stick.lx,stick.ly,stick.rx,stick.ry,
                       stick.sent,(long long)stick.received_us);
                stick_printed++;
            } else {
                portENTER_CRITICAL(&stick_mux);
                stick_dropped++;
                portEXIT_CRITICAL(&stick_mux);
            }
        }
#endif
        event_t e; bool have;
        portENTER_CRITICAL(&mux);
        have=tail!=head;
        if(have) {e=ring[tail];tail=(tail+1)%CAP;}
        unsigned dropped=lost; lost=0;
        portEXIT_CRITICAL(&mux);
        if(dropped) {
            trace_printf("TRACE lost=%u correlation invalidated\n",dropped);
            source=previous=last_handoff=0;ph=pt=inflight=0;window.ambiguous=1;
            have_prev=false;last_tag=TAG_OTHER;
        }
        if(have) {
            if(e.kind==TRACE_SOURCE) source=e.at;
            if(e.kind==TRACE_SEND) {
                unsigned population=(!previous || e.at-previous>100000)?POP_LONE:POP_STREAM;
                unsigned tag=classify_report(&e,&have_prev,&prev_sticks,&prev_buttons);
                if(source) sample(population,0,e.at-source,tag);
                if(previous) {sample(population,2,e.at-previous,tag);if(e.at-previous>100000)window.stalls++;}
                previous=e.at;
                last_population=population;
                last_tag=tag;
                if(inflight)window.ambiguous=1; /* no report transaction token in API */
                if((ph+1)%CAP!=pt) {
                    pending[ph]=(pending_t){e.at,population,tag};
                    ph=(ph+1)%CAP;inflight++;
                } else {
                    window.dropped_sends++;
                    window.ambiguous=1;
                }
            }
            if(e.kind==TRACE_FAILURE || (e.kind==TRACE_DONE && (e.value>>8)!=ESP_HIDD_SUCCESS))
                window.failures++;
            if(e.kind==TRACE_FAILURE)window.ambiguous=1;
            if(e.kind==TRACE_DONE || e.kind==TRACE_FAILURE) {
                if(pt!=ph) {
                    if(!window.ambiguous && e.kind==TRACE_DONE)
                        sample(pending[pt].population,1,e.at-pending[pt].at,pending[pt].tag);
                    pt=(pt+1)%CAP;inflight--;
                }
            }
            if(e.kind==TRACE_HANDOFF) {if(last_handoff)sample(last_population,3,e.at-last_handoff,last_tag);last_handoff=e.at;}
            if(e.kind==TRACE_CONGESTION)window.congested=e.value;
            if(e.kind==TRACE_OPEN || e.kind==TRACE_CLOSE) {
                source=previous=last_handoff=0;ph=pt=inflight=0;
                last_population=POP_LONE;last_tag=TAG_OTHER;
                have_prev=false;window.ambiguous=0;
            }
#if CONFIG_BRIDGE_LATENCY_RAW_EVENTS
            trace_printf("TRACE raw t=%lld kind=%u value=%lu inflight=%u congestion=%u\n",
                   (long long)e.at,e.kind,(unsigned long)e.value,inflight,window.congested);
#endif
            /* RX/SOURCE/SEND are counted via statistics to avoid serial flooding. */
            if(e.kind!=TRACE_RX && e.kind!=TRACE_SOURCE && e.kind!=TRACE_SEND && e.kind!=TRACE_DONE && e.kind!=TRACE_HANDOFF)
                trace_printf("TRACE t=%lld kind=%u value=%lu inflight=%u congestion=%u\n",(long long)e.at,e.kind,(unsigned long)e.value,inflight,window.congested);
        }
#if CONFIG_BRIDGE_LATENCY_STICK_LOG
        if(!have && !have_stick) vTaskDelay(pdMS_TO_TICKS(10));
#else
        if(!have) vTaskDelay(pdMS_TO_TICKS(10));
#endif
        if(esp_timer_get_time()>=deadline) {
            static const char *names[]={"a->b","b->c SEND_REPORT","send cadence","L2CAP handoff cadence"};
            static const char *populations[]={"lone","stream"};
            static const char *tags[]={"stick","button","other"};
            /* Gather tagged values before the aggregate loop sorts s->v in place. */
            for(unsigned p=0;p<POP_COUNT;p++)
                for(unsigned m=0;m<4;m++) {
                    stats_t *s=&window.metric[p][m];
                    for(unsigned t=0;t<TAG_COUNT;t++) {
                        unsigned n=0, overflow=tag_window.overflow[p][m][t];
                        for(unsigned i=0;i<s->n;i++)
                            if(get_sample_tag(p,m,i)==t) tag_scratch[n++]=s->v[i];
                        qsort(tag_scratch,n,sizeof(uint32_t),cmp);
                        unsigned denom=n+overflow;
                        trace_printf("TRACE %s population=%s tag=%s us n=%u mean=%llu p95=%lu p99=%lu max=%lu overflow=%u\n",
                            names[m],populations[p],tags[t],n,
                            (unsigned long long)(denom?tag_window.sum[p][m][t]/denom:0),
                            (unsigned long)(n?tag_scratch[(n*95+99)/100-1]:0),
                            (unsigned long)(n?tag_scratch[(n*99+99)/100-1]:0),
                            (unsigned long)tag_window.max[p][m][t],overflow);
                    }
                }
            for(unsigned p=0;p<POP_COUNT;p++)
                for(unsigned m=0;m<4;m++) {
                    stats_t *s=&window.metric[p][m];qsort(s->v,s->n,sizeof(uint32_t),cmp);
                    unsigned n=s->n;
                    trace_printf("TRACE %s population=%s us n=%u mean=%llu p95=%lu p99=%lu max=%lu overflow=%u\n",
                        names[m],populations[p],n,
                        (unsigned long long)((n+s->overflow)?s->sum/(n+s->overflow):0),
                        (unsigned long)(n?s->v[(n*95+99)/100-1]:0),(unsigned long)(n?s->v[(n*99+99)/100-1]:0),
                        (unsigned long)s->max,(unsigned)s->overflow);
                }
#if CONFIG_BRIDGE_LATENCY_STICK_LOG
            unsigned stick_dropped_now, stick_mismatch_now;
            portENTER_CRITICAL(&stick_mux);
            stick_dropped_now=stick_dropped; stick_dropped=0;
            stick_mismatch_now=stick_mismatch; stick_mismatch=0;
            portEXIT_CRITICAL(&stick_mux);
            trace_printf("TRACE stalls_gt100ms=%u inflight=%u congestion=%u ambiguous=%u failures=%u dropped_sends=%u stick_dropped=%u stick_mismatch=%u\n",
                   window.stalls,inflight,window.congested,window.ambiguous,
                   window.failures,window.dropped_sends,stick_dropped_now,
                   stick_mismatch_now);
            stick_printed=0;
#else
            trace_printf("TRACE stalls_gt100ms=%u inflight=%u congestion=%u ambiguous=%u failures=%u dropped_sends=%u\n",
                   window.stalls,inflight,window.congested,window.ambiguous,window.failures,window.dropped_sends);
#endif
            memset(&window,0,sizeof(window));
            memset(&tag_window,0,sizeof(tag_window));
            deadline=esp_timer_get_time()+5000000;
        }
    }
}
void trace_init(void) {
    if(xTaskCreatePinnedToCore(worker,"lat_trace",4096,NULL,1,NULL,1)==pdPASS) {
#if CONFIG_BRIDGE_LATENCY_LOG_DEFER
        esp_log_set_vprintf(defer_log);
#endif
    } else
        trace_printf("TRACE task creation failed; statistics unavailable\n");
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
    if(input)trace_send_event(esp_timer_get_time(),id,data,len);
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
