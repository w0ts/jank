/* SPDX-License-Identifier: GPL-3.0-only */
/* The headphone DAC (dn2dac.h, docs/dn2-dac.md S4): the I2C probe and the executor of core/jank_tlvdac.h's op lists, the I2S
 * transmitter, and the task that feeds it from core/jank_dacring.h's ring (rate matching "A", underrun fade).
 *
 * The task (core 0, at Wi-Fi's priority: under it, Wi-Fi could hold the core longer than the DMA lasts, and the DMA then sends zeros,
 * a click no ring counter sees) writes 64-frame blocks; i2s_channel_write blocks until the DMA has room, so the
 * I2S clock paces it. Its states:
 *   refilling  the ring is below the target fill (start, or after an underrun): it plays the rest of the underrun's fade, then zeros
 *              (jdr_fade), and takes nothing off the ring;
 *   playing    the ring reached the target: jdr_pull (trimmed by the controller); an underrun goes back to refilling.
 * No packet for GAP_MUTE_MS while refilling (the Digitone stopped, went, or its stream was closed): the runtime mute (analog volume to
 * mute, the soft step, the DAC mute). It is undone (DAC mute off, the volume) when the ring reaches the target again, before the
 * first real block. The register writes run between blocks: 8 DMA buffers (10.7 ms) cover a few writes at 100 kHz; while muted or
 * refilling the DMA plays zeros anyway (auto clear).
 * The ring is shared with the USB client task (dn2dac_push): a spinlock around each push and pull (a 64-frame copy). */
#include "dn2dac.h"
#if JK_DN2_DAC
#include <string.h>
#include "board.h"
#include "board_i2c.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "jank_core.h"
#include "jank_dacring.h"
#include "jank_dacvol.h"
#include "jank_tlvdac.h"
#include "jank_hostdiag.h"
#include "usb_host_mode.h"                /* g_hostdiag: the host record that `diag` prints */

#define BLOCK 64u                          /* frames an I2S write (1.33 ms) and a DMA buffer */
#define DMA_BUFS 8u                        /* 10.7 ms of DMA buffering: 8 x 64 x 8 B = 4 KB internal (was 4, 5.3 ms, until 2026-12-11) */
#define RING_FRAMES 1536u                  /* 32 ms: 12 KB, PSRAM first */
#define RING_TARGET 576u                   /* 12 ms (was 4: the User saw each glitch come with an underrun, 2026-12-11): the cue's added delay */
#define I2C_HZ 100000u                     /* the writes are few: the slow mode, kind to the DAC board's 10 k pull-ups and wires */
#define I2C_TIMEOUT_MS 20
#define RST_LOW_MS 100u                    /* the reset toggle: >= 100 ms low, high, 10 ms (doc step 0) */
#define RST_WAIT_MS 10u
#define I2S_WRITE_TIMEOUT_MS 100u
#define GAP_MUTE_MS 100u                   /* no packet for so long while refilling: the runtime mute */
#define VOL_STEP_MS 10u                    /* the volume slides one cc this often (jdv_step): 127 cc in 1.3 s */
#define TASK_STACK 3072
#define TASK_PRIO 23                       /* Wi-Fi's (23, core 0): it was 20, under Wi-Fi, the USB clients and the host library; a block's
                                              work is a 64-frame copy, a few us */
#define TASK_CORE 0

static const char *TAG = "dac";

static i2c_master_bus_handle_t s_bus;
static uint8_t s_own_bus;                  /* the bus is the DAC's own (deleted on a failure), not the board's shared one */
static i2c_master_dev_handle_t s_dev;
static i2s_chan_handle_t s_tx;
static int32_t *s_ring_buf;
static struct jdr s_ring;                  /* under s_mux */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint8_t s_present, s_up, s_playing, s_muted;
static volatile uint8_t s_state = JK_DAC_UNPROBED;   /* `status` dac= (enum jk_dac_state) */
static volatile uint8_t s_want_cc = DN2DAC_START_CC;
static volatile uint32_t s_gap_max_us;     /* the longest time between two packets while playing, since dn2dac_gap_take_us */
static volatile uint32_t s_last_push_us;   /* the low 32 bits of esp_timer_get_time at the last packet (differences wrap cleanly) */
static uint32_t s_i2c_errors, s_i2s_errors;
static volatile uint32_t s_dma_dry;         /* times the DMA ran out of written blocks while up (it then sends zeros): the task was late */
static uint8_t s_page = JTL_PAGE_UNKNOWN;  /* the task's: the codec's current page */
static uint8_t s_applied_cc = 0xFF;        /* the task's: the level last written (0xFF: none) */
static int32_t s_block[2u * BLOCK];        /* the task's */

static void delay_ms(unsigned ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);      /* + 1 tick: at least ms */
}

/* ---- I2C: the bus, the probe, the op-list executor ---- */

static int bus_write(void *ctx, uint8_t reg, uint8_t value)
{
    const uint8_t b[2] = {reg, value};
    (void)ctx;
    return i2c_master_transmit(s_dev, b, sizeof b, I2C_TIMEOUT_MS) == ESP_OK ? 0 : -1;
}

static void bus_delay(void *ctx, unsigned ms)
{
    (void)ctx;
    delay_ms(ms);
}

static int run_ops(const struct jtl_op *ops, size_t n)
{
    const struct jtl_bus bus = {bus_write, bus_delay, NULL};
    int rc = n ? jtl_run(ops, n, &bus, &s_page) : -1;   /* an empty list: a too-small array, a bug */
    if (rc) {
        s_i2c_errors++;
        if ((s_i2c_errors & (s_i2c_errors - 1u)) == 0)   /* the 1st, 2nd, 4th, 8th ...: a retried mute must not flood the log */
            ESP_LOGE(TAG, "register write failed (%u ops; %lu failures)", (unsigned)n, (unsigned long)s_i2c_errors);
    }
    return rc;
}

static esp_err_t bus_open(void)
{
    const struct board *b = g_board;
    if (b->dac_sda == BOARD_I2C_SDA_GPIO && b->dac_scl == BOARD_I2C_SCL_GPIO) {   /* the board's shared bus (board_i2c.c) */
        s_own_bus = 0;
        return board_i2c_bus(&s_bus);
    }
    i2c_master_bus_config_t bc = {
        .i2c_port = -1,
        .sda_io_num = b->dac_sda,
        .scl_io_num = b->dac_scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,   /* the DAC board's 10 k do the work; these keep a board with nothing on the pins from floating */
    };
    s_own_bus = 1;
    return i2c_new_master_bus(&bc, &s_bus);
}

static void bus_close(void)
{
    if (s_dev && i2c_master_bus_rm_device(s_dev) != ESP_OK)
        ESP_LOGE(TAG, "I2C device not removed");
    s_dev = NULL;
    if (s_bus && s_own_bus && i2c_del_master_bus(s_bus) != ESP_OK)
        ESP_LOGE(TAG, "I2C bus not deleted");
    s_bus = NULL;
}

/* ---- I2S: master TX, 48 kHz, 32-bit stereo Philips, no MCLK out ---- */

/* the driver's queue of sent buffers overflowed: every DMA buffer went out without a new block, zeros are playing */
static IRAM_ATTR bool on_dma_dry(i2s_chan_handle_t h, i2s_event_data_t *ev, void *ctx)
{
    (void)h;
    (void)ev;
    (void)ctx;
    if (s_up)
        s_dma_dry++;
    return false;
}

static esp_err_t i2s_open(void)
{
    const struct board *b = g_board;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG((i2s_port_t)b->dac_i2s_port, I2S_ROLE_MASTER);
    cc.dma_desc_num = DMA_BUFS;
    cc.dma_frame_num = BLOCK;
    cc.auto_clear = true;                   /* nothing written in time: the DMA sends zeros (the PLL keeps its BCLK) */
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(DN2DAC_RATE),   /* MCLK 256 fs (internal only), BCLK 64 fs = 3.072 MHz */
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,        /* the DAC's MCLK pin is a GPIO held low (board_init) */
            .bclk = (gpio_num_t)b->dac_bck,
            .ws = (gpio_num_t)b->dac_ws,
            .dout = (gpio_num_t)b->dac_din,
            .din = I2S_GPIO_UNUSED,
        },
    };
    esp_err_t e = i2s_new_channel(&cc, &s_tx, NULL);
    const i2s_event_callbacks_t cbs = { .on_send_q_ovf = on_dma_dry };
    if (e == ESP_OK)
        e = i2s_channel_init_std_mode(s_tx, &sc);
    if (e == ESP_OK)
        e = i2s_channel_register_event_callback(s_tx, &cbs, NULL);
    if (e == ESP_OK)
        e = i2s_channel_enable(s_tx);
    return e;
}

static void i2s_close(void)
{
    if (!s_tx)
        return;
    i2s_channel_disable(s_tx);              /* (fails only when it was never enabled: nothing to undo then) */
    if (i2s_del_channel(s_tx) != ESP_OK)
        ESP_LOGE(TAG, "I2S channel not deleted");
    s_tx = NULL;
}

/* everything back: no I2S, no bus, the ring freed, RST low (the DAC held in reset) */
static void teardown(void)
{
    s_up = 0;
    s_present = 0;
    i2s_close();
    bus_close();
    heap_caps_free(s_ring_buf);
    s_ring_buf = NULL;
    gpio_set_level((gpio_num_t)g_board->dac_rst, 0);
}

/* ---- the codec's runtime: level, mute ---- */

static void apply_level(uint8_t cc)
{
    struct jtl_op ops[JTL_VOLUME_MAX];
    if (run_ops(ops, jtl_volume_ops(cc, DN2DAC_CEIL_DEFAULT, ops, JTL_VOLUME_MAX)) == 0)
        s_applied_cc = cc;
}

static void set_mute(int on)
{
    struct jtl_op ops[JTL_MUTE_MAX];
    if (run_ops(ops, jtl_mute_ops(on, ops, JTL_MUTE_MAX)) != 0)
        return;
    s_muted = (uint8_t)on;
    if (!on)
        apply_level(s_want_cc);             /* unmute: the DAC mute off, then the volume (docs/dn2-dac.md "Mute / unmute") */
}

/* the register sequence (steps 1-23) and the start-up level (step 24) */
static int codec_init(void)
{
    struct jtl_op ops[JTL_INIT_MAX];
    const struct jtl_cfg cfg = jtl_cfg_default();
    if (run_ops(ops, jtl_init_ops(&cfg, ops, JTL_INIT_MAX)) != 0)
        return -1;
    apply_level(s_want_cc);
    return s_applied_cc == s_want_cc ? 0 : -1;
}

/* ---- the task ---- */

/* one block into s_block: from the ring when playing, else the fade / zeros; the state changes on the ring's fill */
static void fill_block(void)
{
    int under_now = 0;
    portENTER_CRITICAL(&s_mux);
    if (s_playing) {
        uint32_t under = s_ring.underruns;
        jdr_pull(&s_ring, s_block, BLOCK);
        if (s_ring.underruns != under) {
            s_playing = 0;                   /* the block ends in the fade: refill to the target before playing again */
            under_now = 1;
        }
    } else {
        jdr_fade(&s_ring, s_block, BLOCK);
    }
    portEXIT_CRITICAL(&s_mux);
    if (under_now)
        jhd_dac_under(&g_hostdiag, (uint32_t)(esp_timer_get_time() / 1000));   /* when: to set against what the User heard */
}

/* the ring's counters into the host record (`diag`, live over Wi-Fi while hosting), twice a second */
static void record_counters(uint32_t now_ms)
{
    static uint32_t at_ms;
    if (now_ms - at_ms < 500u)
        return;
    at_ms = now_ms;
    portENTER_CRITICAL(&s_mux);
    g_hostdiag.dac_drop = s_ring.trims_drop;
    g_hostdiag.dac_insert = s_ring.trims_insert;
    g_hostdiag.dac_overrun = s_ring.overrun_frames;
    portEXIT_CRITICAL(&s_mux);
    g_hostdiag.dac_i2c_err = s_i2c_errors;
    g_hostdiag.dac_i2s_err = s_i2s_errors;
}

/* between blocks: start playing at the target fill (unmuting first), mute after a gap, the level when it changed */
static void housekeeping(uint32_t *vol_at_ms)
{
    uint32_t fill, now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    portENTER_CRITICAL(&s_mux);
    fill = jdr_fill(&s_ring);
    portEXIT_CRITICAL(&s_mux);
    if (!s_playing && fill >= RING_TARGET) {
        if (s_muted)
            set_mute(0);
        if (!s_muted)
            s_playing = 1;
        return;
    }
    if (!s_playing && !s_muted && (uint32_t)esp_timer_get_time() - s_last_push_us > GAP_MUTE_MS * 1000u) {
        set_mute(1);
        return;
    }
    record_counters(now_ms);
    if (!s_muted && s_want_cc != s_applied_cc && now_ms - *vol_at_ms >= VOL_STEP_MS) {
        *vol_at_ms = now_ms;
        apply_level(jdv_step(s_applied_cc, s_want_cc));
    }
}

static void dac_task(void *arg)
{
    uint32_t vol_at_ms = 0;
    (void)arg;
    if (codec_init() != 0) {
        ESP_LOGE(TAG, "register sequence failed: the DAC is off");
        s_state = JK_DAC_FAILED;
        teardown();
        vTaskDelete(NULL);
        return;
    }
    s_last_push_us = (uint32_t)esp_timer_get_time();
    s_up = 1;
    s_state = JK_DAC_UP;
    ESP_LOGI(TAG, "TLV320DAC3100 up: 48 kHz, level %u (ceil code %u)", (unsigned)s_want_cc, (unsigned)DN2DAC_CEIL_DEFAULT);
    for (;;) {
        size_t written = 0;
        fill_block();
        esp_err_t e = i2s_channel_write(s_tx, s_block, sizeof s_block, &written, I2S_WRITE_TIMEOUT_MS);
        if (e != ESP_OK || written != sizeof s_block) {
            if (s_i2s_errors++ == 0)
                ESP_LOGE(TAG, "I2S write: %s (%u of %u bytes)", esp_err_to_name(e), (unsigned)written, (unsigned)sizeof s_block);
        }
        housekeeping(&vol_at_ms);
    }
}

/* ---- the start ---- */

static void reset_toggle(void)
{
    gpio_num_t rst = (gpio_num_t)g_board->dac_rst;
    gpio_set_level(rst, 0);                 /* (already low since board_init: made sure) */
    delay_ms(RST_LOW_MS);
    gpio_set_level(rst, 1);
    delay_ms(RST_WAIT_MS);
}

static esp_err_t ring_alloc(void)
{
    size_t bytes = (size_t)RING_FRAMES * 2u * sizeof(int32_t);
    s_ring_buf = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_ring_buf)
        s_ring_buf = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_ring_buf)
        return ESP_ERR_NO_MEM;
    jdr_init(&s_ring, s_ring_buf, RING_FRAMES, RING_TARGET);
    return ESP_OK;
}

esp_err_t dn2dac_start(void)
{
    const struct board *b = g_board;
    esp_err_t e;
    if (!BOARD_DAC)
        return ESP_ERR_NOT_SUPPORTED;
    if (s_present)
        return ESP_ERR_INVALID_STATE;
    reset_toggle();
    e = bus_open();
    if (e == ESP_OK)
        e = i2c_master_probe(s_bus, (uint16_t)b->dac_i2c_addr, I2C_TIMEOUT_MS);
    if (e != ESP_OK) {
        ESP_LOGI(TAG, "no DAC at 0x%02x (%s): off", (unsigned)b->dac_i2c_addr, esp_err_to_name(e));
        s_state = JK_DAC_ABSENT;
        teardown();
        return ESP_ERR_NOT_FOUND;
    }
    s_state = JK_DAC_STARTING;
    i2c_device_config_t dc = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = (uint16_t)b->dac_i2c_addr,
        .scl_speed_hz = I2C_HZ,
    };
    e = i2c_master_bus_add_device(s_bus, &dc, &s_dev);
    if (e == ESP_OK)
        e = ring_alloc();
    if (e == ESP_OK)
        e = i2s_open();                     /* BCLK + WCLK run (zeros) before the sequence: the PLL's input */
    if (e == ESP_OK)
        s_present = 1;
    if (e == ESP_OK && xTaskCreatePinnedToCore(dac_task, "dac", TASK_STACK, NULL, TASK_PRIO, NULL, TASK_CORE) != pdPASS)
        e = ESP_ERR_NO_MEM;
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "DAC at 0x%02x, but its start failed: %s", (unsigned)b->dac_i2c_addr, esp_err_to_name(e));
        s_state = JK_DAC_FAILED;
        teardown();
        return e;
    }
    return ESP_OK;
}

esp_err_t dn2dac_probe(void)
{
    const struct board *b = g_board;
    esp_err_t e;
    if (!BOARD_DAC)
        return ESP_ERR_NOT_SUPPORTED;
    if (s_present)
        return ESP_ERR_INVALID_STATE;
    reset_toggle();
    e = bus_open();
    if (e == ESP_OK)
        e = i2c_master_probe(s_bus, (uint16_t)b->dac_i2c_addr, I2C_TIMEOUT_MS);
    ESP_LOGI(TAG, "probe at 0x%02x: %s", (unsigned)b->dac_i2c_addr, e == ESP_OK ? "found" : esp_err_to_name(e));
    s_state = e == ESP_OK ? JK_DAC_FOUND : JK_DAC_ABSENT;
    teardown();                             /* the bus given back, RST low: as board_init left it */
    return e == ESP_OK ? ESP_OK : ESP_ERR_NOT_FOUND;
}

int dn2dac_present(void) { return s_present; }
int dn2dac_up(void) { return s_up; }
int dn2dac_playing(void) { return s_up && !s_muted; }

uint32_t dn2dac_gap_take_us(void)
{
    uint32_t g = s_gap_max_us;
    s_gap_max_us = 0;
    return g;
}

void dn2dac_push(const uint8_t *packet, size_t bytes)
{
    uint32_t now_us;
    if (!s_up)
        return;
    portENTER_CRITICAL(&s_mux);
    jdr_push(&s_ring, (const int32_t *)(const void *)packet, (uint32_t)(bytes / (2u * sizeof(int32_t))));
    portEXIT_CRITICAL(&s_mux);
    now_us = (uint32_t)esp_timer_get_time();
    if (s_playing && now_us - s_last_push_us > s_gap_max_us)
        s_gap_max_us = now_us - s_last_push_us;
    s_last_push_us = now_us;
}

void dn2dac_set_level(uint8_t cc)
{
    s_want_cc = cc > JDV_CC_MAX ? JDV_CC_MAX : cc;
}

void dn2dac_stats(struct dn2dac_stats *out)
{
    memset(out, 0, sizeof *out);
    out->state = BOARD_DAC ? s_state : JK_DAC_NONE;
    out->present = s_present;
    out->up = s_up;
    out->playing = s_playing;
    out->muted = s_muted;
    out->i2c_errors = s_i2c_errors;
    out->i2s_errors = s_i2s_errors;
    out->dma_dry = s_dma_dry;
    if (!s_up)
        return;
    portENTER_CRITICAL(&s_mux);
    out->fill = jdr_fill(&s_ring);
    out->underruns = s_ring.underruns;
    out->overrun_frames = s_ring.overrun_frames;
    out->trims_drop = s_ring.trims_drop;
    out->trims_insert = s_ring.trims_insert;
    out->rate_ppm = s_ring.rate_ppm;
    portEXIT_CRITICAL(&s_mux);
}
#endif
