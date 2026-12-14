/* SPDX-License-Identifier: GPL-3.0-only */
/* A model of ESP-IDF's USB-DWC host HAL (components/hal/include/hal/usb_dwc_hal.h, v5.5.6) for the host test of the HCD's
 * channel sharing (tests/test_hcd_ctrlchan.c). The types and the channel bookkeeping (alloc, free, pending interrupts) are
 * the HAL's own; the registers are replaced by a simulated controller (stub_hcd.c) that the test drives: it raises a
 * channel's or the port's interrupt and the HCD's interrupt handler decodes it through these functions. */
#ifndef STUB_USB_DWC_HAL_H
#define STUB_USB_DWC_HAL_H
#include "stub_esp.h"

#define USB_DWC_QTD_LIST_MEM_ALIGN 512
#define USB_DWC_FRAME_LIST_MEM_ALIGN 512

typedef enum {
    USB_DWC_SPEED_HIGH = 0,
    USB_DWC_SPEED_FULL = 1,
    USB_DWC_SPEED_LOW = 2,
} usb_dwc_speed_t;

typedef enum {
    USB_DWC_XFER_TYPE_CTRL = 0,
    USB_DWC_XFER_TYPE_ISOCHRONOUS = 1,
    USB_DWC_XFER_TYPE_BULK = 2,
    USB_DWC_XFER_TYPE_INTR = 3,
} usb_dwc_xfer_type_t;

typedef enum {
    USB_HAL_FRAME_LIST_LEN_8 = 8,
    USB_HAL_FRAME_LIST_LEN_16 = 16,
    USB_HAL_FRAME_LIST_LEN_32 = 32,
    USB_HAL_FRAME_LIST_LEN_64 = 64,
} usb_hal_frame_list_len_t;

typedef struct {
    unsigned int in_mps;
    unsigned int non_periodic_out_mps;
    unsigned int periodic_out_mps;
} usb_hal_fifo_mps_limits_t;

typedef struct {
    uint32_t rx_fifo_lines;
    uint32_t nptx_fifo_lines;
    uint32_t ptx_fifo_lines;
} usb_dwc_hal_fifo_config_t;

typedef enum {
    USB_DWC_HAL_PORT_EVENT_NONE,
    USB_DWC_HAL_PORT_EVENT_CHAN,
    USB_DWC_HAL_PORT_EVENT_CONN,
    USB_DWC_HAL_PORT_EVENT_DISCONN,
    USB_DWC_HAL_PORT_EVENT_ENABLED,
    USB_DWC_HAL_PORT_EVENT_DISABLED,
    USB_DWC_HAL_PORT_EVENT_OVRCUR,
    USB_DWC_HAL_PORT_EVENT_OVRCUR_CLR,
    USB_DWC_HAL_PORT_EVENT_REMOTE_WAKEUP,
} usb_dwc_hal_port_event_t;

typedef enum {
    USB_DWC_HAL_CHAN_EVENT_CPLT,
    USB_DWC_HAL_CHAN_EVENT_ERROR,
    USB_DWC_HAL_CHAN_EVENT_HALT_REQ,
    USB_DWC_HAL_CHAN_EVENT_NONE,
} usb_dwc_hal_chan_event_t;

typedef enum {
    USB_DWC_HAL_CHAN_ERROR_XCS_XACT = 0,
    USB_DWC_HAL_CHAN_ERROR_BNA,
    USB_DWC_HAL_CHAN_ERROR_PKT_BBL,
    USB_DWC_HAL_CHAN_ERROR_STALL,
} usb_dwc_hal_chan_error_t;

#define USB_DWC_HAL_XFER_DESC_FLAG_IN 0x01
#define USB_DWC_HAL_XFER_DESC_FLAG_SETUP 0x02
#define USB_DWC_HAL_XFER_DESC_FLAG_HOC 0x04

#define USB_DWC_HAL_XFER_DESC_STS_SUCCESS 0
#define USB_DWC_HAL_XFER_DESC_STS_PKTERR 1
#define USB_DWC_HAL_XFER_DESC_STS_BUFFER_ERR 2
#define USB_DWC_HAL_XFER_DESC_STS_NOT_EXECUTED 3

/* a transfer descriptor: what the simulated controller needs to know of one */
typedef struct {
    const void *buf;
    uint32_t len;
    uint32_t flags;
    uint32_t filled;
} usb_dwc_ll_dma_qtd_t;

typedef struct {
    union {
        struct {
            usb_dwc_xfer_type_t type: 2;
            uint32_t bEndpointAddress: 8;
            uint32_t mps: 11;
            uint32_t dev_addr: 8;
            uint32_t ls_via_fs_hub: 1;
            uint32_t reserved2: 2;
        };
        uint32_t val;
    };
    struct {
        unsigned int interval;
        uint32_t offset;
        bool is_hs;
    } periodic;
} usb_dwc_hal_ep_char_t;

typedef struct {
    union {
        struct {
            uint32_t active: 1;
            uint32_t halt_requested: 1;
            uint32_t reserved: 2;
            uint32_t chan_idx: 4;
            uint32_t reserved24: 24;
        };
        uint32_t val;
    } flags;
    void *regs;                            /* the simulated channel (stub_hcd.c's struct sim_chan) */
    usb_dwc_hal_chan_error_t error;
    usb_dwc_xfer_type_t type;
    void *chan_ctx;
} usb_dwc_hal_chan_t;

typedef struct {
    void *dev;
    uint32_t *periodic_frame_list;
    usb_hal_frame_list_len_t frame_list_len;
    usb_dwc_hal_fifo_config_t fifo_config;
    struct {
        unsigned chan_num_total;
        unsigned hsphy_type;
        unsigned fifo_size;
    } constant_config;
    union {
        struct {
            uint32_t dbnc_lock_enabled: 1;
            uint32_t fifo_sizes_set: 1;
            uint32_t periodic_sched_enabled: 1;
            uint32_t reserved: 5;
            uint32_t reserved24: 24;
        };
        uint32_t val;
    } flags;
    struct {
        int num_allocated;
        uint32_t chan_pend_intrs_msk;
        usb_dwc_hal_chan_t **hdls;
    } channels;
} usb_dwc_hal_context_t;

void usb_dwc_hal_init(usb_dwc_hal_context_t *hal, int port_id);
void usb_dwc_hal_deinit(usb_dwc_hal_context_t *hal);
void usb_dwc_hal_core_soft_reset(usb_dwc_hal_context_t *hal);
bool usb_dwc_hal_fifo_config_is_valid(const usb_dwc_hal_context_t *hal, const usb_dwc_hal_fifo_config_t *config);
void usb_dwc_hal_set_fifo_config(usb_dwc_hal_context_t *hal, const usb_dwc_hal_fifo_config_t *config);
void usb_dwc_hal_get_mps_limits(usb_dwc_hal_context_t *hal, usb_hal_fifo_mps_limits_t *mps_limits);
void usb_dwc_hal_port_init(usb_dwc_hal_context_t *hal);
void usb_dwc_hal_port_deinit(usb_dwc_hal_context_t *hal);
void usb_dwc_hal_port_toggle_power(usb_dwc_hal_context_t *hal, bool power_on);
void usb_dwc_hal_port_toggle_reset(usb_dwc_hal_context_t *hal, bool enable);
void usb_dwc_hal_port_enable(usb_dwc_hal_context_t *hal);
void usb_dwc_hal_port_disable(usb_dwc_hal_context_t *hal);
void usb_dwc_hal_port_suspend(usb_dwc_hal_context_t *hal);
void usb_dwc_hal_port_toggle_resume(usb_dwc_hal_context_t *hal, bool enable);
bool usb_dwc_hal_port_check_if_connected(usb_dwc_hal_context_t *hal);
usb_dwc_speed_t usb_dwc_hal_port_get_conn_speed(usb_dwc_hal_context_t *hal);
void usb_dwc_hal_disable_debounce_lock(usb_dwc_hal_context_t *hal);
void usb_dwc_hal_port_set_frame_list(usb_dwc_hal_context_t *hal, uint32_t *frame_list, usb_hal_frame_list_len_t len);
void usb_dwc_hal_port_periodic_enable(usb_dwc_hal_context_t *hal);
uint32_t usb_dwc_hal_port_get_cur_frame_num(usb_dwc_hal_context_t *hal);

bool usb_dwc_hal_chan_alloc(usb_dwc_hal_context_t *hal, usb_dwc_hal_chan_t *chan_obj, void *chan_ctx);
void usb_dwc_hal_chan_free(usb_dwc_hal_context_t *hal, usb_dwc_hal_chan_t *chan_obj);
void usb_dwc_hal_chan_set_ep_char(usb_dwc_hal_context_t *hal, usb_dwc_hal_chan_t *chan_obj, usb_dwc_hal_ep_char_t *ep_char);
void usb_dwc_hal_chan_set_dir(usb_dwc_hal_chan_t *chan_obj, bool is_in);
void usb_dwc_hal_chan_set_pid(usb_dwc_hal_chan_t *chan_obj, int pid);
void usb_dwc_hal_chan_activate(usb_dwc_hal_chan_t *chan_obj, void *xfer_desc_list, int desc_list_len, int start_idx);
int usb_dwc_hal_chan_get_qtd_idx(usb_dwc_hal_chan_t *chan_obj);
bool usb_dwc_hal_chan_request_halt(usb_dwc_hal_chan_t *chan_obj);
static inline void usb_dwc_hal_chan_mark_halted(usb_dwc_hal_chan_t *chan_obj) { chan_obj->flags.active = 0; }
static inline usb_dwc_hal_chan_error_t usb_dwc_hal_chan_get_error(usb_dwc_hal_chan_t *chan_obj) { return chan_obj->error; }
static inline void *usb_dwc_hal_chan_get_context(usb_dwc_hal_chan_t *chan_obj) { return chan_obj->chan_ctx; }

void usb_dwc_hal_xfer_desc_fill(void *desc_list, uint32_t desc_idx, uint8_t *xfer_data_ptr, int xfer_len, uint32_t flags);
void usb_dwc_hal_xfer_desc_clear(void *desc_list, uint32_t desc_idx);
void usb_dwc_hal_xfer_desc_parse(void *desc_list, uint32_t desc_idx, int *xfer_rem_len, int *xfer_status);

usb_dwc_hal_port_event_t usb_dwc_hal_decode_intr(usb_dwc_hal_context_t *hal);
usb_dwc_hal_chan_t *usb_dwc_hal_get_chan_pending_intr(usb_dwc_hal_context_t *hal);
usb_dwc_hal_chan_event_t usb_dwc_hal_chan_decode_intr(usb_dwc_hal_chan_t *chan_obj);

#endif
