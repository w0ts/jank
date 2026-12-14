/* SPDX-License-Identifier: GPL-3.0-only */
/* The simulated USB-DWC controller under ESP-IDF's HCD in the host test (tests/test_hcd_ctrlchan.c, stub_hcd.c). */
#ifndef SIM_H
#define SIM_H
#include "hal/usb_dwc_hal.h"

#define SIM_CHANS 8                            /* the S3: OTG_NUM_HOST_CHAN */

void sim_reset(void);                          /* before hcd_install: a fresh controller, nothing connected */
void sim_set_connected(int connected);
void sim_isr(void);                            /* run the HCD's interrupt handler once (outside any critical section) */
void sim_port_event(usb_dwc_hal_port_event_t ev);    /* the port raises ev; the handler runs */
void sim_chan_done(int idx);                   /* channel idx halts after its descriptor (HOC): CPLT pending */
void sim_chan_error(int idx, usb_dwc_hal_chan_error_t err);   /* channel idx halts with an error */
int sim_chan_of(const void *pipe);             /* the channel the pipe holds now, -1: none */
int sim_chan_active(int idx);                  /* the HAL's active flag of the channel's current owner */
int sim_chan_activations(int idx);             /* transfers started on channel idx since its last allocation */
uint32_t sim_chan_dev_addr(int idx);           /* what the channel's endpoint characteristics were last set to */
uint32_t sim_chan_mps(int idx);
int sim_num_allocated(void);                   /* the HAL's count of allocated channels */
uint32_t sim_ticks(void);
void sim_on_delay(void (*fn)(void));           /* called from every vTaskDelay (a "task" doing something while the HCD waits) */
int sim_log_errors(void);

#endif
