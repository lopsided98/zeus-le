// SPDX-License-Identifier: GPL-3.0-or-later
#include <nrfx_egu.h>
#include <nrfx_timer.h>
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#include <zephyr/ipc/ipc_service.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "hci_ipc.h"
#include "zeus/protocol.h"
#include "zeus/sync.h"

// Zephyr internal headers, order is important
// clang-format off
#include <bluetooth/controller/ll_sw/pdu_df.h>
#include <bluetooth/controller/ll_sw/nordic/lll/pdu_vendor.h>
#include <bluetooth/controller/ll_sw/pdu.h>
// clang-format on

LOG_MODULE_REGISTER(central_net);

#define PACKET_TIMER_EGU_IDX 0
#define PACKET_TIMER_IDX 2

static struct packet_timer {
    uint8_t seq;
    nrfx_egu_t egu;
    nrfx_timer_t timer;
    struct ipc_ept ept;
    struct onoff_client hf_cli;
} packet_timer = {
    .egu = NRFX_EGU_INSTANCE(NRF_EGU_INST_GET(PACKET_TIMER_EGU_IDX)),
    .timer = NRFX_TIMER_INSTANCE(NRF_TIMER_INST_GET(PACKET_TIMER_IDX)),
};

NRFX_INSTANCE_IRQ_HANDLER_DEFINE(egu, PACKET_TIMER_EGU_IDX, &packet_timer.egu);

static const struct ipc_ept_cfg packet_timer_ept_cfg = {
    .name = "packet_timer",
};

static void packet_timer_isr(uint8_t event_idx, void *context) {
    struct packet_timer *t = (struct packet_timer *)context;

    const struct pdu_adv *pdu = (const struct pdu_adv *)NRF_RADIO->PACKETPTR;
    if (!pdu) {
        LOG_WRN("Null PDU");
        return;
    }
    // Check PDU type, but this is not enough because all extended advertising
    // packets share the same type
    if (pdu->type != PDU_ADV_TYPE_AUX_SYNC_IND) return;
    // Make sure there is no extended advertising header. All extended
    // advertising packets except the periodic packet have a header.
    if (pdu->adv_ext_ind.ext_hdr_len != 0) return;

    const struct zeus_sync_msg msg = {
        .seq = t->seq++,
        .time = nrfx_timer_capture_get(&t->timer, NRF_TIMER_CC_CHANNEL0),
    };

    ipc_service_send(&t->ept, &msg, sizeof(msg));
}

static int packet_timer_init(void) {
    int err;
    const struct device *ipc = DEVICE_DT_GET(DT_NODELABEL(ipc0));

    err = ipc_service_open_instance(ipc);
    if (err < 0 && err != -EALREADY) {
        LOG_ERR("failed to initialize IPC (err %d)\n", err);
        return err;
    }
    err = ipc_service_register_endpoint(ipc, &packet_timer.ept,
                                        &packet_timer_ept_cfg);
    if (err < 0) {
        LOG_ERR("failed to register IPC endpoint (err %d)\n", err);
        return err;
    }

    // Setup 32-bit 16 MHz timer to capture on radio end event
    err = nrfx_timer_init(&packet_timer.timer,
                          &(nrfx_timer_config_t){
                              .frequency = ZEUS_TIME_NOMINAL_FREQ,
                              .mode = NRF_TIMER_MODE_TIMER,
                              .bit_width = NRF_TIMER_BIT_WIDTH_32,
                          },
                          NULL);
    if (err) {
        LOG_ERR("failed to initialize timer (err %d)\n", err);
        return err;
    }

    // Subscribe to radio end event through existing DPPI channel configured by
    // BLE driver
    nrf_timer_subscribe_set(packet_timer.timer.p_reg, NRF_TIMER_TASK_CAPTURE0,
                            HAL_SW_SWITCH_TIMER_CLEAR_PPI);

    IRQ_CONNECT(NRFX_IRQ_NUMBER_GET(NRF_EGU_INST_GET(PACKET_TIMER_EGU_IDX)), 5,
                nrfx_isr,
                NRFX_CONCAT_3(nrfx_egu_, PACKET_TIMER_EGU_IDX, _irq_handler),
                0);

    nrfx_egu_init(&packet_timer.egu, NRFX_EGU_DEFAULT_CONFIG_IRQ_PRIORITY,
                  packet_timer_isr, &packet_timer);

    // Use EGU to fire interrupt when packet is transmitted
    nrf_egu_subscribe_set(packet_timer.egu.p_reg, NRF_EGU_TASK_TRIGGER0,
                          HAL_SW_SWITCH_TIMER_CLEAR_PPI);
    nrfx_egu_int_enable(&packet_timer.egu, NRF_EGU_INT_TRIGGERED0);

    // Keep HFCLK enabled and using HFXO all the time. This is required because
    // we need an accurate clock to run the timer.
    nrf_clock_control_request_sync(DEVICE_DT_GET_ONE(nordic_nrf_clock_hfclk),
                                   NULL, K_FOREVER);

    // Start the timer
    nrfx_timer_enable(&packet_timer.timer);

    return 0;
}

int main(void) {
    int err;

    err = packet_timer_init();
    if (err) {
        return err;
    }

    err = hci_ipc_init();
    if (err) {
        return err;
    }

    LOG_INF("Booted");

    return 0;
}