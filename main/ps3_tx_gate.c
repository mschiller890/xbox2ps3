#include "ps3_tx_gate.h"
#include "ps3_bt.h"
#include "esp_timer.h"
#include "latency.h"
/* Pinned ESP-IDF 5.5.7 definitions: never guess the private LCB layout. */
#include "l2c_int.h"

static uint16_t s_input_cid;
static uint32_t s_pending;
static int64_t s_started_us;

uint32_t ps3_tx_gate_pending(void)
{
    return __atomic_load_n(&s_pending, __ATOMIC_ACQUIRE);
}

static void publish(uint32_t pending)
{
    uint32_t previous = __atomic_exchange_n(&s_pending, pending, __ATOMIC_ACQ_REL);
    if (previous && !pending) {
        if (s_started_us) latency_sample(LAT_ACL_BUSY, esp_timer_get_time() - s_started_us);
        s_started_us = 0;
        ps3_bt_notify_input();
    }
}

void ps3_tx_gate_begin(uint16_t cid)
{
    s_input_cid = cid;
    if (!ps3_tx_gate_pending()) s_started_us = esp_timer_get_time();
    /* Close the gate before DataWrite can synchronously call tx_complete.
     * That callback means dequeue, and must not reopen the controller slot. */
    publish(1);
}

void ps3_tx_gate_update(void)
{
    tL2C_CCB *ccb = s_input_cid ? l2cu_find_ccb_by_cid(NULL, s_input_cid) : NULL;
    uint32_t pending = 0;
    if (ccb && ccb->p_lcb) {
        pending = ccb->p_lcb->sent_not_acked;
        if (ccb->p_lcb->link_xmit_data_q)
            pending += list_length(ccb->p_lcb->link_xmit_data_q);
        if (ccb->xmit_hold_q) pending += fixed_queue_length(ccb->xmit_hold_q);
    }
    publish(pending);
}

void ps3_tx_gate_disconnect(uint16_t cid)
{
    if (cid == s_input_cid) {
        s_input_cid = 0;
        s_started_us = 0; /* Link teardown is not a successful TX completion. */
        publish(0);
    }
}

extern void __real_l2c_link_process_num_completed_pkts(uint8_t *event, uint8_t len);
void __wrap_l2c_link_process_num_completed_pkts(uint8_t *event, uint8_t len)
{
    /* The SDK validates the event, returns credits, and drains queued traffic
     * first. Recheck our own link after that; BLE completions cannot release
     * a still-busy PS3 link. Completion does not prove game consumption. */
    __real_l2c_link_process_num_completed_pkts(event, len);
    ps3_tx_gate_update();
}
