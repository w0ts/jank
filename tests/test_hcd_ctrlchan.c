/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of ESP-IDF's HCD (components/usb/hcd_dwc.c, v5.5.6) with third_party/idf-usb-shared-ctrl-chan.patch: control
 * pipes hold one of the controller's 8 channels only while a transfer runs, so a hub, a Launchpad and a Digitone II with its
 * audio (9 pipes, 6 of them not control) fit. The HCD is compiled as it is built for the firmware; under it a simulated
 * controller (tests/hcd_ctrlchan/stub_hcd.c) whose interrupts the test raises. Exit status: the number of failed checks. */
#include <stdio.h>
#include <string.h>
#include "hcd.h"
#include "sim.h"
#include "usb_private.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

#define MAX_PIPES 12
static hcd_port_handle_t s_port;
static hcd_pipe_event_t s_last_event[MAX_PIPES];
static int s_events[MAX_PIPES];
static hcd_pipe_handle_t s_pipes[MAX_PIPES];
static int s_npipes;

static bool port_cb(hcd_port_handle_t port_hdl, hcd_port_event_t port_event, void *user_arg, bool in_isr)
{
    (void)port_hdl;
    (void)port_event;
    (void)user_arg;
    (void)in_isr;
    return false;
}

static bool pipe_cb(hcd_pipe_handle_t pipe_hdl, hcd_pipe_event_t pipe_event, void *user_arg, bool in_isr)
{
    int id = (int)(intptr_t)user_arg;
    (void)pipe_hdl;
    (void)in_isr;
    s_last_event[id] = pipe_event;
    s_events[id]++;
    return false;
}

/* the port up to an enabled full-speed device, as usb_host does it: power, connection (debounced), reset */
static void port_up(void)
{
    hcd_config_t cfg = {.intr_flags = ESP_INTR_FLAG_LOWMED, .fifo_config = NULL, .peripheral_map = 1};
    hcd_port_config_t pcfg = {.callback = port_cb, .callback_arg = NULL, .context = NULL};
    sim_reset();
    memset(s_last_event, 0, sizeof s_last_event);
    memset(s_events, 0, sizeof s_events);
    s_npipes = 0;
    CHECK(hcd_install(&cfg) == ESP_OK);
    CHECK(hcd_port_init(0, &pcfg, &s_port) == ESP_OK);
    CHECK(hcd_port_command(s_port, HCD_PORT_CMD_POWER_ON) == ESP_OK);
    sim_set_connected(1);
    sim_port_event(USB_DWC_HAL_PORT_EVENT_CONN);
    CHECK(hcd_port_handle_event(s_port) == HCD_PORT_EVENT_CONNECTION);
    CHECK(hcd_port_command(s_port, HCD_PORT_CMD_RESET) == ESP_OK);
    CHECK(hcd_port_get_state(s_port) == HCD_PORT_STATE_ENABLED);
}

static hcd_pipe_handle_t pipe_new(uint8_t dev_addr, const usb_ep_desc_t *ep, esp_err_t want)
{
    hcd_pipe_handle_t p = NULL;
    hcd_pipe_config_t c = {.callback = pipe_cb, .callback_arg = (void *)(intptr_t)s_npipes, .context = NULL,
                           .ep_desc = ep, .dev_speed = USB_SPEED_FULL, .dev_addr = dev_addr};
    esp_err_t e = hcd_pipe_alloc(s_port, &c, &p);
    CHECK(e == want);
    if (e != ESP_OK)
        return NULL;
    s_pipes[s_npipes++] = p;
    return p;
}

static int pipe_id(hcd_pipe_handle_t p)
{
    for (int i = 0; i < s_npipes; i++)
        if (s_pipes[i] == p)
            return i;
    return -1;
}

static const usb_ep_desc_t EP_HUB_INTR = {.bLength = 7, .bDescriptorType = 5, .bEndpointAddress = 0x81, .bmAttributes = 3, .wMaxPacketSize = 8, .bInterval = 12};
static const usb_ep_desc_t EP_MIDI_OUT = {.bLength = 7, .bDescriptorType = 5, .bEndpointAddress = 0x01, .bmAttributes = 2, .wMaxPacketSize = 64, .bInterval = 0};
static const usb_ep_desc_t EP_MIDI_IN = {.bLength = 7, .bDescriptorType = 5, .bEndpointAddress = 0x82, .bmAttributes = 2, .wMaxPacketSize = 64, .bInterval = 0};
static const usb_ep_desc_t EP_AUDIO_IN = {.bLength = 7, .bDescriptorType = 5, .bEndpointAddress = 0x83, .bmAttributes = 5, .wMaxPacketSize = 392, .bInterval = 1};

/* the Jank's set behind a hub: hub (control, interrupt IN), Launchpad X (control, MIDI OUT, MIDI IN), Digitone II (control,
 * MIDI OUT, MIDI IN, audio iso IN): 9 pipes, 6 not control */
struct rig {
    hcd_pipe_handle_t hub, hub_intr, lp, lp_out, lp_in, dn2, dn2_out, dn2_in, dn2_audio;
};

static struct rig rig_up(void)
{
    struct rig r;
    port_up();
    r.hub = pipe_new(1, NULL, ESP_OK);
    r.hub_intr = pipe_new(1, &EP_HUB_INTR, ESP_OK);
    r.lp = pipe_new(2, NULL, ESP_OK);
    r.lp_out = pipe_new(2, &EP_MIDI_OUT, ESP_OK);
    r.lp_in = pipe_new(2, &EP_MIDI_IN, ESP_OK);
    r.dn2 = pipe_new(3, NULL, ESP_OK);
    r.dn2_out = pipe_new(3, &EP_MIDI_OUT, ESP_OK);
    r.dn2_in = pipe_new(3, &EP_MIDI_IN, ESP_OK);
    r.dn2_audio = pipe_new(3, &EP_AUDIO_IN, ESP_OK);
    return r;
}

/* a control transfer: GET_DESCRIPTOR (IN, 18 bytes: setup, data, status) or SET_CONFIGURATION (no data: setup, status) */
static urb_t *ctrl_urb(int with_data)
{
    urb_t *u = urb_alloc(sizeof(usb_setup_packet_t) + 64, 0);
    usb_setup_packet_t *s = (usb_setup_packet_t *)u->transfer.data_buffer;
    s->bmRequestType = with_data ? 0x80 : 0x00;
    s->bRequest = with_data ? 6 : 9;
    s->wValue = with_data ? 0x0100 : 1;
    s->wIndex = 0;
    s->wLength = with_data ? 18 : 0;
    u->transfer.num_bytes = (int)sizeof(usb_setup_packet_t) + (with_data ? 18 : 0);
    return u;
}

/* the pipe's channel completes each stage of its control transfer: 3 with a data stage, 2 without */
static void ctrl_finish(hcd_pipe_handle_t p, int stages)
{
    for (int s = 0; s < stages; s++) {
        int idx = sim_chan_of(p);
        CHECK(idx >= 0 && sim_chan_active(idx));
        if (idx < 0)
            return;
        sim_chan_done(idx);
        sim_isr();
    }
}

static urb_t *dequeue_one(hcd_pipe_handle_t p)
{
    urb_t *u = hcd_urb_dequeue(p);
    CHECK(u != NULL);
    return u;
}

/* every pipe halted, flushed, emptied and freed, the port powered off and the driver gone: nothing may be left */
static void rig_down(void)
{
    for (int i = 0; i < s_npipes; i++) {
        CHECK(hcd_pipe_command(s_pipes[i], HCD_PIPE_CMD_HALT) == ESP_OK);
        CHECK(hcd_pipe_command(s_pipes[i], HCD_PIPE_CMD_FLUSH) == ESP_OK);
        urb_t *u;
        while ((u = hcd_urb_dequeue(s_pipes[i])) != NULL)
            urb_free(u);
        CHECK(hcd_pipe_free(s_pipes[i]) == ESP_OK);
    }
    s_npipes = 0;
    CHECK(sim_num_allocated() == 0);
    CHECK(hcd_port_command(s_port, HCD_PORT_CMD_POWER_OFF) == ESP_OK);
    CHECK(hcd_port_deinit(s_port) == ESP_OK);
    CHECK(hcd_uninstall() == ESP_OK);
}

/* 9 pipes on 8 channels: the 3 control pipes hold none until they transfer; non-control pipes may take 7, never all 8 */
static void test_alloc_budget(void)
{
    struct rig r = rig_up();
    CHECK(s_npipes == 9);
    CHECK(sim_num_allocated() == 6);
    CHECK(sim_chan_of(r.hub) < 0 && sim_chan_of(r.lp) < 0 && sim_chan_of(r.dn2) < 0);
    CHECK(sim_chan_of(r.dn2_audio) >= 0 && sim_chan_of(r.hub_intr) >= 0);
    int errors = sim_log_errors();
    hcd_pipe_handle_t seventh = pipe_new(4, &EP_MIDI_IN, ESP_OK);
    CHECK(seventh != NULL && sim_num_allocated() == 7);
    pipe_new(4, &EP_MIDI_OUT, ESP_ERR_NOT_SUPPORTED);          /* the last channel stays for control transfers */
    CHECK(sim_num_allocated() == 7 && sim_log_errors() == errors + 1);
    rig_down();
}

/* a control transfer takes a channel with the pipe's endpoint characteristics, and gives it back when it is done */
static void test_ctrl_takes_and_gives_back(void)
{
    struct rig r = rig_up();
    urb_t *u = ctrl_urb(1);
    CHECK(hcd_urb_enqueue(r.dn2, u) == ESP_OK);
    int idx = sim_chan_of(r.dn2);
    CHECK(idx >= 0 && sim_chan_active(idx) && sim_num_allocated() == 7);
    CHECK(idx >= 0 && sim_chan_dev_addr(idx) == 3 && sim_chan_mps(idx) == 64);
    ctrl_finish(r.dn2, 3);
    CHECK(s_last_event[pipe_id(r.dn2)] == HCD_PIPE_EVENT_URB_DONE);
    CHECK(sim_chan_of(r.dn2) < 0 && sim_num_allocated() == 6);
    u = dequeue_one(r.dn2);
    CHECK(u && u->transfer.status == USB_TRANSFER_STATUS_COMPLETED && u->transfer.actual_num_bytes == u->transfer.num_bytes);
    /* two transfers queued back to back: the channel stays for the second, then goes */
    urb_t *a = ctrl_urb(0), *b = ctrl_urb(1);
    CHECK(hcd_urb_enqueue(r.lp, a) == ESP_OK && hcd_urb_enqueue(r.lp, b) == ESP_OK);
    idx = sim_chan_of(r.lp);
    ctrl_finish(r.lp, 2);
    CHECK(sim_chan_of(r.lp) == idx && sim_chan_active(idx) && sim_chan_activations(idx) == 3);
    ctrl_finish(r.lp, 3);
    CHECK(sim_chan_of(r.lp) < 0 && hcd_pipe_get_num_urbs(r.lp) == 2);
    CHECK(dequeue_one(r.lp) == a && dequeue_one(r.lp) == b);
    CHECK(a->transfer.status == USB_TRANSFER_STATUS_COMPLETED && b->transfer.status == USB_TRANSFER_STATUS_COMPLETED);
    urb_free(u);
    urb_free(a);
    urb_free(b);
    rig_down();
}

/* all channels taken: a control transfer waits (queued, no error) and starts when a control pipe gives a channel back */
static void test_ctrl_waits_for_a_channel(void)
{
    struct rig r = rig_up();
    urb_t *h = ctrl_urb(0), *l = ctrl_urb(1), *d = ctrl_urb(1);
    CHECK(hcd_urb_enqueue(r.hub, h) == ESP_OK);
    CHECK(hcd_urb_enqueue(r.lp, l) == ESP_OK);
    CHECK(sim_num_allocated() == 8);
    int hub_idx = sim_chan_of(r.hub);
    CHECK(hcd_urb_enqueue(r.dn2, d) == ESP_OK);                 /* no channel: it waits */
    CHECK(sim_chan_of(r.dn2) < 0 && d->hcd_ptr == r.dn2 && s_events[pipe_id(r.dn2)] == 0);
    CHECK(hcd_urb_dequeue(r.dn2) == NULL);                       /* queued, not done */
    CHECK(hcd_pipe_get_state(r.dn2) == HCD_PIPE_STATE_ACTIVE);
    ctrl_finish(r.hub, 2);                                       /* the hub's transfer ends: its channel goes to the Digitone */
    CHECK(sim_chan_of(r.hub) < 0 && sim_chan_of(r.dn2) == hub_idx && sim_chan_active(hub_idx));
    CHECK(hub_idx >= 0 && sim_chan_dev_addr(hub_idx) == 3);
    CHECK(sim_num_allocated() == 8);
    ctrl_finish(r.lp, 3);
    CHECK(sim_num_allocated() == 7);
    ctrl_finish(r.dn2, 3);
    CHECK(sim_num_allocated() == 6);
    CHECK(dequeue_one(r.hub) == h && dequeue_one(r.lp) == l && dequeue_one(r.dn2) == d);
    CHECK(d->transfer.status == USB_TRANSFER_STATUS_COMPLETED);
    urb_free(h);
    urb_free(l);
    urb_free(d);
    rig_down();
}

/* waiting control pipes start oldest first */
static void test_waiters_in_order(void)
{
    struct rig r = rig_up();
    pipe_new(4, &EP_MIDI_IN, ESP_OK);                            /* 7 held: one channel for all control pipes */
    urb_t *l = ctrl_urb(1), *h = ctrl_urb(0), *d = ctrl_urb(0);
    CHECK(hcd_urb_enqueue(r.lp, l) == ESP_OK);
    CHECK(hcd_urb_enqueue(r.hub, h) == ESP_OK);
    CHECK(hcd_urb_enqueue(r.dn2, d) == ESP_OK);
    CHECK(sim_chan_of(r.hub) < 0 && sim_chan_of(r.dn2) < 0);
    ctrl_finish(r.lp, 3);
    CHECK(sim_chan_of(r.hub) >= 0 && sim_chan_of(r.dn2) < 0);
    ctrl_finish(r.hub, 2);
    CHECK(sim_chan_of(r.dn2) >= 0);
    ctrl_finish(r.dn2, 2);
    CHECK(sim_num_allocated() == 7);
    CHECK(dequeue_one(r.lp) == l && dequeue_one(r.hub) == h && dequeue_one(r.dn2) == d);
    urb_free(l);
    urb_free(h);
    urb_free(d);
    rig_down();
}

/* a waiting pipe that is halted leaves the wait (its URB is canceled by the flush), and a later transfer works */
static void test_halt_flush_waiting(void)
{
    struct rig r = rig_up();
    pipe_new(4, &EP_MIDI_IN, ESP_OK);
    urb_t *l = ctrl_urb(1), *d = ctrl_urb(1);
    CHECK(hcd_urb_enqueue(r.lp, l) == ESP_OK);
    CHECK(hcd_urb_enqueue(r.dn2, d) == ESP_OK);
    CHECK(hcd_pipe_command(r.dn2, HCD_PIPE_CMD_HALT) == ESP_OK);
    CHECK(hcd_pipe_get_state(r.dn2) == HCD_PIPE_STATE_HALTED);
    CHECK(hcd_pipe_command(r.dn2, HCD_PIPE_CMD_FLUSH) == ESP_OK);
    CHECK(s_last_event[pipe_id(r.dn2)] == HCD_PIPE_EVENT_URB_DONE);
    CHECK(dequeue_one(r.dn2) == d && d->transfer.status == USB_TRANSFER_STATUS_CANCELED);
    ctrl_finish(r.lp, 3);
    CHECK(sim_chan_of(r.dn2) < 0 && sim_num_allocated() == 7);   /* the halted pipe was not started */
    CHECK(hcd_pipe_command(r.dn2, HCD_PIPE_CMD_CLEAR) == ESP_OK);
    CHECK(hcd_urb_enqueue(r.dn2, d) == ESP_OK && sim_chan_of(r.dn2) >= 0);
    ctrl_finish(r.dn2, 3);
    CHECK(dequeue_one(r.dn2) == d && d->transfer.status == USB_TRANSFER_STATUS_COMPLETED);
    CHECK(dequeue_one(r.lp) == l);
    urb_free(l);
    urb_free(d);
    rig_down();
}

/* halting a control pipe in the middle of its transfer: the halt interrupt gives the channel to the waiting pipe */
static void test_halt_executing(void)
{
    struct rig r = rig_up();
    pipe_new(4, &EP_MIDI_IN, ESP_OK);
    urb_t *l = ctrl_urb(1), *d = ctrl_urb(0);
    CHECK(hcd_urb_enqueue(r.lp, l) == ESP_OK);
    int idx = sim_chan_of(r.lp);
    sim_chan_done(idx);                                          /* the setup stage only */
    sim_isr();
    CHECK(sim_chan_of(r.lp) == idx && sim_chan_active(idx));
    CHECK(hcd_urb_enqueue(r.dn2, d) == ESP_OK && sim_chan_of(r.dn2) < 0);
    CHECK(hcd_pipe_command(r.lp, HCD_PIPE_CMD_HALT) == ESP_OK); /* waits for the halt interrupt */
    CHECK(hcd_pipe_get_state(r.lp) == HCD_PIPE_STATE_HALTED);
    CHECK(sim_chan_of(r.lp) < 0 && sim_chan_of(r.dn2) == idx);
    CHECK(hcd_pipe_command(r.lp, HCD_PIPE_CMD_FLUSH) == ESP_OK);
    CHECK(dequeue_one(r.lp) == l && l->transfer.status == USB_TRANSFER_STATUS_CANCELED);
    CHECK(hcd_pipe_command(r.lp, HCD_PIPE_CMD_CLEAR) == ESP_OK);
    ctrl_finish(r.dn2, 2);
    CHECK(dequeue_one(r.dn2) == d && d->transfer.status == USB_TRANSFER_STATUS_COMPLETED);
    CHECK(sim_num_allocated() == 7);
    urb_free(l);
    urb_free(d);
    rig_down();
}

/* a STALL halts the pipe and frees its channel; clearing it with a URB queued takes a channel again */
static void test_stall(void)
{
    struct rig r = rig_up();
    urb_t *a = ctrl_urb(1), *b = ctrl_urb(0);
    CHECK(hcd_urb_enqueue(r.dn2, a) == ESP_OK);
    int idx = sim_chan_of(r.dn2);
    sim_chan_error(idx, USB_DWC_HAL_CHAN_ERROR_STALL);
    sim_isr();
    CHECK(s_last_event[pipe_id(r.dn2)] == HCD_PIPE_EVENT_ERROR_STALL);
    CHECK(hcd_pipe_get_state(r.dn2) == HCD_PIPE_STATE_HALTED);
    CHECK(sim_chan_of(r.dn2) < 0 && sim_num_allocated() == 6);
    CHECK(dequeue_one(r.dn2) == a && a->transfer.status == USB_TRANSFER_STATUS_STALL);
    CHECK(hcd_pipe_command(r.dn2, HCD_PIPE_CMD_HALT) == ESP_OK);   /* as usbh does: halt (already), flush, clear */
    CHECK(hcd_pipe_command(r.dn2, HCD_PIPE_CMD_FLUSH) == ESP_OK);
    CHECK(hcd_pipe_command(r.dn2, HCD_PIPE_CMD_CLEAR) == ESP_OK);
    CHECK(hcd_urb_enqueue(r.dn2, b) == ESP_OK && sim_chan_of(r.dn2) >= 0);
    ctrl_finish(r.dn2, 2);
    CHECK(dequeue_one(r.dn2) == b && b->transfer.status == USB_TRANSFER_STATUS_COMPLETED);
    urb_free(a);
    urb_free(b);
    rig_down();
}

/* enumeration: the default pipe is made at address 0 with MPS 64 and changed with no channel: the next channel gets them */
static void test_address_and_mps_update(void)
{
    struct rig r = rig_up();
    hcd_pipe_handle_t p = pipe_new(0, NULL, ESP_OK);
    CHECK(hcd_pipe_update_dev_addr(p, 5) == ESP_OK);
    CHECK(hcd_pipe_update_mps(p, 8) == ESP_OK);
    CHECK(sim_chan_of(p) < 0 && hcd_pipe_get_mps(p) == 8);
    urb_t *u = ctrl_urb(0);
    CHECK(hcd_urb_enqueue(p, u) == ESP_OK);
    int idx = sim_chan_of(p);
    CHECK(idx >= 0 && sim_chan_dev_addr(idx) == 5 && sim_chan_mps(idx) == 8);
    ctrl_finish(p, 2);
    CHECK(dequeue_one(p) == u);
    urb_free(u);
    (void)r;
    rig_down();
}

/* a non-control pipe freed: its channel goes at once to a waiting control pipe */
static void test_free_starts_waiter(void)
{
    struct rig r = rig_up();
    hcd_pipe_handle_t extra = pipe_new(4, &EP_MIDI_IN, ESP_OK);
    urb_t *l = ctrl_urb(1), *d = ctrl_urb(1);
    CHECK(hcd_urb_enqueue(r.lp, l) == ESP_OK);
    CHECK(hcd_urb_enqueue(r.dn2, d) == ESP_OK && sim_chan_of(r.dn2) < 0);
    CHECK(hcd_pipe_free(extra) == ESP_OK);
    s_pipes[--s_npipes] = NULL;
    CHECK(sim_chan_of(r.dn2) >= 0 && sim_num_allocated() == 8);
    ctrl_finish(r.dn2, 3);
    ctrl_finish(r.lp, 3);
    CHECK(sim_num_allocated() == 6);
    CHECK(dequeue_one(r.lp) == l && dequeue_one(r.dn2) == d);
    urb_free(l);
    urb_free(d);
    rig_down();
}

/* a non-control pipe made while control transfers hold every free channel: it waits for one to be given back */
static hcd_pipe_handle_t s_finish_on_delay;
static void finish_on_delay(void)
{
    if (s_finish_on_delay && sim_chan_of(s_finish_on_delay) >= 0) {
        hcd_pipe_handle_t p = s_finish_on_delay;
        s_finish_on_delay = NULL;
        ctrl_finish(p, 2);
    }
}

static void test_alloc_waits_for_ctrl(void)
{
    port_up();
    hcd_pipe_handle_t hub = pipe_new(1, NULL, ESP_OK), lp = pipe_new(2, NULL, ESP_OK), dn2 = pipe_new(3, NULL, ESP_OK);
    pipe_new(1, &EP_HUB_INTR, ESP_OK);
    pipe_new(2, &EP_MIDI_OUT, ESP_OK);
    pipe_new(2, &EP_MIDI_IN, ESP_OK);
    pipe_new(3, &EP_MIDI_OUT, ESP_OK);
    pipe_new(3, &EP_MIDI_IN, ESP_OK);
    urb_t *h = ctrl_urb(0), *l = ctrl_urb(1), *d = ctrl_urb(1);
    CHECK(hcd_urb_enqueue(hub, h) == ESP_OK && hcd_urb_enqueue(lp, l) == ESP_OK && hcd_urb_enqueue(dn2, d) == ESP_OK);
    CHECK(sim_num_allocated() == 8);                            /* 5 held + 3 control transfers */
    s_finish_on_delay = hub;
    sim_on_delay(finish_on_delay);
    uint32_t t0 = sim_ticks();
    hcd_pipe_handle_t audio = pipe_new(3, &EP_AUDIO_IN, ESP_OK);   /* the Digitone's audio, opened during the transfers */
    CHECK(audio != NULL && sim_chan_of(audio) >= 0 && sim_ticks() - t0 >= 1 && sim_ticks() - t0 < 100);
    CHECK(sim_num_allocated() == 8);
    /* nothing gives a channel back: after the wait the alloc fails as before the patch */
    int errors = sim_log_errors();
    t0 = sim_ticks();
    pipe_new(4, &EP_MIDI_IN, ESP_ERR_NOT_SUPPORTED);
    CHECK(sim_ticks() - t0 >= 100 && sim_log_errors() == errors + 1);
    sim_on_delay(NULL);
    ctrl_finish(lp, 3);
    ctrl_finish(dn2, 3);
    CHECK(sim_num_allocated() == 6);
    CHECK(dequeue_one(hub) == h && dequeue_one(lp) == l && dequeue_one(dn2) == d);
    urb_free(h);
    urb_free(l);
    urb_free(d);
    rig_down();
}

/* a port reset with idle control pipes (no channel): only pipes that hold one get their registers set again */
static void test_port_reset_idle(void)
{
    struct rig r = rig_up();
    CHECK(hcd_port_command(s_port, HCD_PORT_CMD_RESET) == ESP_OK);
    CHECK(hcd_port_get_state(s_port) == HCD_PORT_STATE_ENABLED);
    CHECK(sim_num_allocated() == 6);
    urb_t *u = ctrl_urb(1);
    CHECK(hcd_urb_enqueue(r.hub, u) == ESP_OK);
    ctrl_finish(r.hub, 3);
    CHECK(dequeue_one(r.hub) == u && u->transfer.status == USB_TRANSFER_STATUS_COMPLETED);
    urb_free(u);
    rig_down();
}

/* the device goes while one control transfer runs and another waits: halt and flush (as usbh) end both with NO_DEVICE,
 * the channels come back, nothing is started, and the port can be recovered */
static void test_disconnect(void)
{
    struct rig r = rig_up();
    pipe_new(4, &EP_MIDI_IN, ESP_OK);
    urb_t *l = ctrl_urb(1), *d = ctrl_urb(1);
    CHECK(hcd_urb_enqueue(r.lp, l) == ESP_OK);
    CHECK(hcd_urb_enqueue(r.dn2, d) == ESP_OK && sim_chan_of(r.dn2) < 0);
    sim_set_connected(0);
    sim_port_event(USB_DWC_HAL_PORT_EVENT_DISCONN);
    CHECK(hcd_port_get_state(s_port) == HCD_PORT_STATE_RECOVERY);
    CHECK(hcd_port_handle_event(s_port) == HCD_PORT_EVENT_DISCONNECTION);
    CHECK(hcd_pipe_command(r.lp, HCD_PIPE_CMD_HALT) == ESP_OK);  /* port gone: marked halted, no interrupt waited for */
    CHECK(hcd_pipe_command(r.lp, HCD_PIPE_CMD_FLUSH) == ESP_OK);
    CHECK(sim_chan_of(r.lp) < 0 && sim_chan_of(r.dn2) < 0);     /* given back, the waiter not started (no device) */
    CHECK(dequeue_one(r.lp) == l && l->transfer.status == USB_TRANSFER_STATUS_NO_DEVICE);
    CHECK(hcd_pipe_command(r.dn2, HCD_PIPE_CMD_HALT) == ESP_OK);
    CHECK(hcd_pipe_command(r.dn2, HCD_PIPE_CMD_FLUSH) == ESP_OK);
    CHECK(dequeue_one(r.dn2) == d && d->transfer.status == USB_TRANSFER_STATUS_NO_DEVICE);
    for (int i = 0; i < s_npipes; i++) {
        CHECK(hcd_pipe_command(s_pipes[i], HCD_PIPE_CMD_HALT) == ESP_OK);
        CHECK(hcd_pipe_command(s_pipes[i], HCD_PIPE_CMD_FLUSH) == ESP_OK);
        CHECK(hcd_pipe_free(s_pipes[i]) == ESP_OK);
    }
    s_npipes = 0;
    CHECK(sim_num_allocated() == 0);
    CHECK(hcd_port_recover(s_port) == ESP_OK);
    CHECK(hcd_port_deinit(s_port) == ESP_OK);
    CHECK(hcd_uninstall() == ESP_OK);
    urb_free(l);
    urb_free(d);
}

/* non-control pipes keep their channel across transfers, as before */
static void test_bulk_keeps_channel(void)
{
    struct rig r = rig_up();
    int idx = sim_chan_of(r.lp_out);
    urb_t *u = urb_alloc(64, 0);
    u->transfer.num_bytes = 4;
    CHECK(hcd_urb_enqueue(r.lp_out, u) == ESP_OK && sim_chan_active(idx));
    sim_chan_done(idx);
    sim_isr();
    CHECK(s_last_event[pipe_id(r.lp_out)] == HCD_PIPE_EVENT_URB_DONE);
    CHECK(sim_chan_of(r.lp_out) == idx && !sim_chan_active(idx) && sim_num_allocated() == 6);
    CHECK(dequeue_one(r.lp_out) == u && u->transfer.status == USB_TRANSFER_STATUS_COMPLETED);
    urb_free(u);
    rig_down();
}

int main(void)
{
    test_alloc_budget();
    test_ctrl_takes_and_gives_back();
    test_ctrl_waits_for_a_channel();
    test_waiters_in_order();
    test_halt_flush_waiting();
    test_halt_executing();
    test_stall();
    test_address_and_mps_update();
    test_free_starts_waiter();
    test_alloc_waits_for_ctrl();
    test_port_reset_idle();
    test_disconnect();
    test_bulk_keeps_channel();
    printf("test_hcd_ctrlchan: %d checks, %d failed\n", checks, fails);
    return fails;
}
