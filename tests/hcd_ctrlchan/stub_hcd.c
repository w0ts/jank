/* SPDX-License-Identifier: GPL-3.0-only */
/* The ESP-IDF and FreeRTOS stand-ins of stub_esp.h and the simulated USB-DWC controller behind hal/usb_dwc_hal.h, for the
 * host test of ESP-IDF's HCD (hcd_dwc.c) with third_party/idf-usb-shared-ctrl-chan.patch. The channel bookkeeping
 * (usb_dwc_hal_chan_alloc/free, the pending-interrupt mask) follows ESP-IDF v5.5.6's usb_dwc_hal.c; the registers are
 * replaced by struct sim_chan, whose interrupts the test raises. */
#include <stdarg.h>
#include <stdio.h>
#include "sim.h"

struct sim_chan {
    int unmasked;                              /* HAINTMSK bit: the channel is allocated */
    int pending;                               /* an interrupt waits */
    int error;                                 /* the pending interrupt is an error halt */
    usb_dwc_hal_chan_error_t err;
    usb_dwc_hal_ep_char_t ep;                  /* HCCHAR as last set */
    int ep_set;
    int activations;
};

static struct {
    usb_dwc_hal_context_t *hal;
    struct sim_chan ch[SIM_CHANS];
    usb_dwc_hal_port_event_t port_q[8];
    int port_qn;
    int connected;
    int port_enabled;
    TickType_t ticks;
    intr_handler_t isr;
    void *isr_arg;
    int intr_en;
    int crit;
    int in_isr;
    void (*on_delay)(void);
    int log_errors;
} S;

static void fail(const char *what)
{
    fprintf(stderr, "hcd sim: %s\n", what);
    abort();
}

/* ------------------------------------------------ test side ------------------------------------------------ */

void sim_reset(void)
{
    memset(&S, 0, sizeof S);
}

void sim_set_connected(int connected) { S.connected = connected; }
uint32_t sim_ticks(void) { return S.ticks; }
void sim_on_delay(void (*fn)(void)) { S.on_delay = fn; }
int sim_log_errors(void) { return S.log_errors; }
int sim_num_allocated(void) { return S.hal->channels.num_allocated; }

void sim_isr(void)
{
    if (S.crit != 0 || S.in_isr)
        fail("interrupt inside a critical section");
    if (!S.intr_en || !S.isr)
        fail("interrupt while disabled");
    S.in_isr = 1;
    S.isr(S.isr_arg);
    S.in_isr = 0;
}

static int sim_something_pending(void)
{
    if (S.port_qn > 0)
        return 1;
    for (int i = 0; i < SIM_CHANS; i++)
        if (S.ch[i].pending && S.ch[i].unmasked)
            return 1;
    return 0;
}

/* run the handler while the controller has interrupts to give: 1 if it ran */
static int sim_deliver(void)
{
    int ran = 0;
    while (S.intr_en && sim_something_pending()) {
        sim_isr();
        ran = 1;
    }
    return ran;
}

void sim_port_event(usb_dwc_hal_port_event_t ev)
{
    if (S.port_qn >= 8)
        fail("port event queue full");
    S.port_q[S.port_qn++] = ev;
    sim_deliver();
}

void sim_chan_done(int idx)
{
    if (idx < 0 || idx >= SIM_CHANS || !S.ch[idx].unmasked)
        fail("done on a channel no one holds");
    S.ch[idx].pending = 1;
    S.ch[idx].error = 0;
}

void sim_chan_error(int idx, usb_dwc_hal_chan_error_t err)
{
    if (idx < 0 || idx >= SIM_CHANS || !S.ch[idx].unmasked)
        fail("error on a channel no one holds");
    S.ch[idx].pending = 1;
    S.ch[idx].error = 1;
    S.ch[idx].err = err;
}

int sim_chan_of(const void *pipe)
{
    for (unsigned i = 0; i < S.hal->constant_config.chan_num_total; i++)
        if (S.hal->channels.hdls[i] && S.hal->channels.hdls[i]->chan_ctx == pipe)
            return (int)i;
    return -1;
}

int sim_chan_active(int idx) { return S.hal->channels.hdls[idx] ? (int)S.hal->channels.hdls[idx]->flags.active : 0; }
int sim_chan_activations(int idx) { return S.ch[idx].activations; }
uint32_t sim_chan_dev_addr(int idx) { return S.ch[idx].ep.dev_addr; }
uint32_t sim_chan_mps(int idx) { return S.ch[idx].ep.mps; }

/* -------------------------------------------- ESP-IDF, FreeRTOS -------------------------------------------- */

const usb_dwc_info_t usb_dwc_info = {.controllers = {{.irq = 38, .irq_2nd_cpu = -1}}};

const char *esp_err_to_name(esp_err_t e)
{
    (void)e;
    return "esp_err";
}

void stub_log(char level, const char *tag, const char *fmt, ...)
{
    (void)tag;
    (void)fmt;
    if (level == 'E')
        S.log_errors++;
}

TaskHandle_t xTaskGetCurrentTaskHandle(void) { return (TaskHandle_t)&S; }

uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait)
{
    (void)clear;
    (void)wait;
    if (!sim_deliver())
        fail("a task waits for a notification that no interrupt will give");
    return 1;
}

void vTaskNotifyGiveFromISR(TaskHandle_t t, BaseType_t *woken)
{
    (void)t;
    *woken = pdFALSE;
}

BaseType_t xTaskNotifyGive(TaskHandle_t t)
{
    (void)t;
    return pdTRUE;
}

void vTaskDelay(TickType_t ticks)
{
    if (S.crit != 0)
        fail("vTaskDelay inside a critical section");
    S.ticks += ticks;
    if (S.on_delay)
        S.on_delay();
    sim_deliver();
}

TickType_t xTaskGetTickCount(void) { return S.ticks; }

SemaphoreHandle_t xSemaphoreCreateMutex(void) { return malloc(1); }
void vSemaphoreDelete(SemaphoreHandle_t s) { free(s); }

BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t wait)
{
    (void)s;
    (void)wait;
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t s)
{
    (void)s;
    return pdTRUE;
}

void esp_rom_delay_us(uint32_t us) { (void)us; }

void stub_enter(stub_lock_t *l, int isr)
{
    if (isr != S.in_isr)
        fail(isr ? "ISR critical section outside the interrupt" : "task critical section inside the interrupt");
    if (l->depth != 0 || S.crit != 0)
        fail("nested critical section");
    l->depth = 1;
    S.crit = 1;
}

void stub_exit(stub_lock_t *l, int isr)
{
    if (isr != S.in_isr || l->depth != 1)
        fail("unbalanced critical section");
    l->depth = 0;
    S.crit = 0;
}

void *heap_caps_aligned_calloc(size_t align, size_t n, size_t size, uint32_t caps)
{
    void *p = NULL;
    (void)caps;
    if (posix_memalign(&p, align < sizeof(void *) ? sizeof(void *) : align, n * size ? n * size : 1) != 0)
        return NULL;
    memset(p, 0, n * size);
    return p;
}

void *heap_caps_calloc(size_t n, size_t size, uint32_t caps)
{
    (void)caps;
    return calloc(n, size);
}

void *heap_caps_malloc(size_t size, uint32_t caps)
{
    (void)caps;
    return malloc(size);
}

void heap_caps_free(void *p) { free(p); }

esp_err_t esp_cache_get_alignment(uint32_t heap_caps, size_t *out_alignment)
{
    (void)heap_caps;
    *out_alignment = 0;
    return ESP_OK;
}

esp_err_t esp_cache_msync(void *addr, size_t size, int flags)
{
    (void)addr;
    (void)size;
    (void)flags;
    return ESP_OK;
}

esp_err_t esp_intr_alloc(int source, int flags, intr_handler_t handler, void *arg, intr_handle_t *ret_handle)
{
    (void)source;
    S.isr = handler;
    S.isr_arg = arg;
    S.intr_en = !(flags & ESP_INTR_FLAG_INTRDISABLED);
    *ret_handle = (intr_handle_t)&S;
    return ESP_OK;
}

esp_err_t esp_intr_free(intr_handle_t h)
{
    (void)h;
    S.isr = NULL;
    S.intr_en = 0;
    return ESP_OK;
}

esp_err_t esp_intr_enable(intr_handle_t h)
{
    (void)h;
    S.intr_en = 1;
    return ESP_OK;
}

esp_err_t esp_intr_disable(intr_handle_t h)
{
    (void)h;
    S.intr_en = 0;
    return ESP_OK;
}

/* ------------------------------------------------ the HAL ------------------------------------------------- */

void usb_dwc_hal_init(usb_dwc_hal_context_t *hal, int port_id)
{
    (void)port_id;
    memset(hal, 0, sizeof *hal);
    hal->dev = &S;
    hal->constant_config.chan_num_total = SIM_CHANS;
    hal->constant_config.fifo_size = 256;
    S.hal = hal;
}

void usb_dwc_hal_deinit(usb_dwc_hal_context_t *hal) { hal->dev = NULL; }

void usb_dwc_hal_core_soft_reset(usb_dwc_hal_context_t *hal)
{
    hal->periodic_frame_list = NULL;
    hal->flags.val = 0;
    hal->channels.num_allocated = 0;
    hal->channels.chan_pend_intrs_msk = 0;
    if (hal->channels.hdls)
        for (unsigned i = 0; i < hal->constant_config.chan_num_total; i++)
            hal->channels.hdls[i] = NULL;
    memset(S.ch, 0, sizeof S.ch);
    S.port_qn = 0;
}

bool usb_dwc_hal_fifo_config_is_valid(const usb_dwc_hal_context_t *hal, const usb_dwc_hal_fifo_config_t *config)
{
    return config->rx_fifo_lines + config->nptx_fifo_lines + config->ptx_fifo_lines <= hal->constant_config.fifo_size;
}

void usb_dwc_hal_set_fifo_config(usb_dwc_hal_context_t *hal, const usb_dwc_hal_fifo_config_t *config)
{
    for (unsigned i = 0; i < hal->constant_config.chan_num_total; i++)
        if (hal->channels.hdls[i] && hal->channels.hdls[i]->flags.active)
            fail("FIFO set with an active channel");
    hal->fifo_config = *config;
    hal->flags.fifo_sizes_set = 1;
}

void usb_dwc_hal_get_mps_limits(usb_dwc_hal_context_t *hal, usb_hal_fifo_mps_limits_t *mps_limits)
{
    if (!hal->flags.fifo_sizes_set)
        fail("MPS limits before the FIFO");
    mps_limits->in_mps = 1024;
    mps_limits->non_periodic_out_mps = 1024;
    mps_limits->periodic_out_mps = 1024;
}

void usb_dwc_hal_port_init(usb_dwc_hal_context_t *hal) { (void)hal; }
void usb_dwc_hal_port_deinit(usb_dwc_hal_context_t *hal) { (void)hal; }
void usb_dwc_hal_port_toggle_power(usb_dwc_hal_context_t *hal, bool power_on) { (void)hal; (void)power_on; }

void usb_dwc_hal_port_toggle_reset(usb_dwc_hal_context_t *hal, bool enable)
{
    (void)hal;
    if (S.port_qn >= 7)
        fail("port event queue full");
    if (enable && S.port_enabled) {
        S.port_enabled = 0;
        S.port_q[S.port_qn++] = USB_DWC_HAL_PORT_EVENT_DISABLED;
    } else if (!enable && S.connected) {
        S.port_enabled = 1;
        S.port_q[S.port_qn++] = USB_DWC_HAL_PORT_EVENT_ENABLED;
    }
}

void usb_dwc_hal_port_enable(usb_dwc_hal_context_t *hal) { (void)hal; }

void usb_dwc_hal_port_disable(usb_dwc_hal_context_t *hal)
{
    (void)hal;
    S.port_enabled = 0;
    S.port_q[S.port_qn++] = USB_DWC_HAL_PORT_EVENT_DISABLED;
}

void usb_dwc_hal_port_suspend(usb_dwc_hal_context_t *hal) { (void)hal; }
void usb_dwc_hal_port_toggle_resume(usb_dwc_hal_context_t *hal, bool enable) { (void)hal; (void)enable; }
bool usb_dwc_hal_port_check_if_connected(usb_dwc_hal_context_t *hal) { (void)hal; return S.connected; }
usb_dwc_speed_t usb_dwc_hal_port_get_conn_speed(usb_dwc_hal_context_t *hal) { (void)hal; return USB_DWC_SPEED_FULL; }
void usb_dwc_hal_disable_debounce_lock(usb_dwc_hal_context_t *hal) { hal->flags.dbnc_lock_enabled = 0; }

void usb_dwc_hal_port_set_frame_list(usb_dwc_hal_context_t *hal, uint32_t *frame_list, usb_hal_frame_list_len_t len)
{
    hal->periodic_frame_list = frame_list;
    hal->frame_list_len = len;
}

void usb_dwc_hal_port_periodic_enable(usb_dwc_hal_context_t *hal) { hal->flags.periodic_sched_enabled = 1; }
uint32_t usb_dwc_hal_port_get_cur_frame_num(usb_dwc_hal_context_t *hal) { (void)hal; return S.ticks; }

bool usb_dwc_hal_chan_alloc(usb_dwc_hal_context_t *hal, usb_dwc_hal_chan_t *chan_obj, void *chan_ctx)
{
    if (!hal->channels.hdls || !hal->flags.fifo_sizes_set)
        fail("channel allocated before the port was set up");
    if (hal->channels.num_allocated == (int)hal->constant_config.chan_num_total)
        return false;
    int chan_idx = -1;
    for (unsigned i = 0; i < hal->constant_config.chan_num_total; i++) {
        if (hal->channels.hdls[i] == NULL) {
            hal->channels.hdls[i] = chan_obj;
            chan_idx = (int)i;
            hal->channels.num_allocated++;
            break;
        }
    }
    if (chan_idx < 0)
        fail("allocated count and handles disagree");
    memset(chan_obj, 0, sizeof *chan_obj);
    chan_obj->flags.chan_idx = (uint32_t)chan_idx;
    chan_obj->regs = &S.ch[chan_idx];
    chan_obj->chan_ctx = chan_ctx;
    /* the HAL clears the channel's interrupts and unmasks it (HCINT, HAINTMSK) */
    memset(&S.ch[chan_idx], 0, sizeof S.ch[chan_idx]);
    S.ch[chan_idx].unmasked = 1;
    return true;
}

void usb_dwc_hal_chan_free(usb_dwc_hal_context_t *hal, usb_dwc_hal_chan_t *chan_obj)
{
    if (chan_obj->flags.active)
        fail("freeing an active channel");
    if (hal->channels.hdls[chan_obj->flags.chan_idx] != chan_obj)
        fail("freeing a channel the object does not hold");
    S.ch[chan_obj->flags.chan_idx].unmasked = 0;
    hal->channels.hdls[chan_obj->flags.chan_idx] = NULL;
    hal->channels.num_allocated--;
    if (hal->channels.num_allocated < 0)
        fail("negative channel count");
}

void usb_dwc_hal_chan_set_ep_char(usb_dwc_hal_context_t *hal, usb_dwc_hal_chan_t *chan_obj, usb_dwc_hal_ep_char_t *ep_char)
{
    (void)hal;
    struct sim_chan *c = chan_obj->regs;
    if (chan_obj->flags.active)
        fail("endpoint characteristics set on an active channel");
    if (hal->channels.hdls[chan_obj->flags.chan_idx] != chan_obj)
        fail("endpoint characteristics set on a channel the object does not hold");
    c->ep = *ep_char;
    c->ep_set = 1;
    chan_obj->type = ep_char->type;
}

void usb_dwc_hal_chan_set_dir(usb_dwc_hal_chan_t *chan_obj, bool is_in)
{
    (void)is_in;
    if (chan_obj->flags.active)
        fail("direction set on an active channel");
}

void usb_dwc_hal_chan_set_pid(usb_dwc_hal_chan_t *chan_obj, int pid)
{
    (void)pid;
    if (chan_obj->flags.active)
        fail("PID set on an active channel");
}

void usb_dwc_hal_chan_activate(usb_dwc_hal_chan_t *chan_obj, void *xfer_desc_list, int desc_list_len, int start_idx)
{
    struct sim_chan *c = chan_obj->regs;
    (void)xfer_desc_list;
    (void)desc_list_len;
    (void)start_idx;
    if (chan_obj->flags.active)
        fail("activating an active channel");
    if (!c->unmasked || S.hal->channels.hdls[chan_obj->flags.chan_idx] != chan_obj)
        fail("activating a channel the object does not hold");
    if (!c->ep_set)
        fail("activating a channel without endpoint characteristics");
    chan_obj->flags.active = 1;
    c->activations++;
}

int usb_dwc_hal_chan_get_qtd_idx(usb_dwc_hal_chan_t *chan_obj) { (void)chan_obj; return 0; }

bool usb_dwc_hal_chan_request_halt(usb_dwc_hal_chan_t *chan_obj)
{
    struct sim_chan *c = chan_obj->regs;
    if (!chan_obj->flags.active)
        return true;
    /* disabling the channel raises its halted interrupt, which the HAL then reports as HALT_REQ */
    chan_obj->flags.halt_requested = 1;
    c->pending = 1;
    return false;
}

void usb_dwc_hal_xfer_desc_fill(void *desc_list, uint32_t desc_idx, uint8_t *xfer_data_ptr, int xfer_len, uint32_t flags)
{
    usb_dwc_ll_dma_qtd_t *q = (usb_dwc_ll_dma_qtd_t *)desc_list + desc_idx;
    q->buf = xfer_data_ptr;
    q->len = (uint32_t)xfer_len;
    q->flags = flags;
    q->filled = 1;
}

void usb_dwc_hal_xfer_desc_clear(void *desc_list, uint32_t desc_idx)
{
    memset((usb_dwc_ll_dma_qtd_t *)desc_list + desc_idx, 0, sizeof(usb_dwc_ll_dma_qtd_t));
}

void usb_dwc_hal_xfer_desc_parse(void *desc_list, uint32_t desc_idx, int *xfer_rem_len, int *xfer_status)
{
    usb_dwc_ll_dma_qtd_t *q = (usb_dwc_ll_dma_qtd_t *)desc_list + desc_idx;
    *xfer_rem_len = 0;                         /* every byte moved */
    *xfer_status = q->filled ? USB_DWC_HAL_XFER_DESC_STS_SUCCESS : USB_DWC_HAL_XFER_DESC_STS_NOT_EXECUTED;
}

usb_dwc_hal_port_event_t usb_dwc_hal_decode_intr(usb_dwc_hal_context_t *hal)
{
    if (S.port_qn > 0) {                       /* port events first, as the HAL */
        usb_dwc_hal_port_event_t ev = S.port_q[0];
        memmove(S.port_q, S.port_q + 1, (size_t)(--S.port_qn) * sizeof S.port_q[0]);
        return ev;
    }
    uint32_t msk = 0;
    for (int i = 0; i < SIM_CHANS; i++)
        if (S.ch[i].pending && S.ch[i].unmasked)
            msk |= 1u << i;
    if (msk) {
        hal->channels.chan_pend_intrs_msk = msk;
        return USB_DWC_HAL_PORT_EVENT_CHAN;
    }
    return USB_DWC_HAL_PORT_EVENT_NONE;
}

usb_dwc_hal_chan_t *usb_dwc_hal_get_chan_pending_intr(usb_dwc_hal_context_t *hal)
{
    int chan_num = __builtin_ffs((int)hal->channels.chan_pend_intrs_msk);
    if (chan_num) {
        hal->channels.chan_pend_intrs_msk &= ~(1u << (chan_num - 1));
        return hal->channels.hdls[chan_num - 1];
    }
    return NULL;
}

usb_dwc_hal_chan_event_t usb_dwc_hal_chan_decode_intr(usb_dwc_hal_chan_t *chan_obj)
{
    struct sim_chan *c = chan_obj->regs;
    if (!c->pending)
        fail("channel interrupt with no bits (the HAL aborts)");
    c->pending = 0;
    if (c->error) {
        chan_obj->error = c->err;
        chan_obj->flags.active = 0;
        return USB_DWC_HAL_CHAN_EVENT_ERROR;
    }
    chan_obj->flags.active = 0;
    if (chan_obj->flags.halt_requested) {
        chan_obj->flags.halt_requested = 0;
        return USB_DWC_HAL_CHAN_EVENT_HALT_REQ;
    }
    return USB_DWC_HAL_CHAN_EVENT_CPLT;
}
