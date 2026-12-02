/* SPDX-License-Identifier: GPL-3.0-only */
/* Settings in NVS: one blob with a version. Anything unreadable falls back to the defaults. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "jank_conf.h"
#include "jank_usbrole.h"
#include "nvs.h"

#define NS "jank"
#define KEY "cfg1"
#define KEY_USB "usb1"                 /* USB DEVICE / HOST, AUDIO > SOURCE, AUTO BAR, USB MIDI CLOCK, LOW CONFIDENCE, THRESHOLD,
                                        * RATE: seven bytes, apart from the release's blob (an older, shorter one keeps the rest's
                                        * defaults) */
#define KEY_USB_SET "usbset"           /* the USB role was chosen (jk_cfg.usb_set): its own key, so "usb1" stays the size an older firmware reads */
#define KEY_LAT "lat1"                 /* beat_latency per audio source, the auto bases (core/jank_lat.h jla_pack) */
#define KEY_NETS "nets"                /* the saved Wi-Fi networks (core/jank_nets.h jk_nets_pack): apart from the blob, which keeps
                                        * ssid / pass (the network last set) for a firmware without the list */
#define KEY_TRIM "latt"                /* the AUDIO SHIFTs on top (jla_pack_trim, M2h): none stored (an older firmware's): 0 */
/* what is stored is the struct up to the beat-follow bench settings: a stick flashed with this build keeps its group, name
 * and Wi-Fi, and one flashed back to the release reads the same blob (no setting of the bench build is saved) */
#define STORED_SIZE JK_CFG_STORED
_Static_assert(STORED_SIZE == 130, "the release's blob was 130 bytes");
static const char *TAG = "store";

static int valid(const struct jk_cfg *c)
{
    return jk_channel(c->group) && c->filter <= JK_FILTER_ALL && c->transport <= JK_TRANSPORT_AUTO && c->quantum >= 1u && c->quantum <= JK_QUANTUM_MAX
           && c->offset_10us >= -JK_OFFSET_MAX_10US && c->offset_10us <= JK_OFFSET_MAX_10US && memchr(c->name, 0, sizeof c->name);
}

static void load_usb(nvs_handle_t h, struct jk_cfg *c)
{
    uint8_t u[9];                      /* usb, source, autobar (since M2c), usbmidi (since M2d), lowconf, threshold (since M2e),
                                        * rate (since M2i): a shorter blob keeps the defaults. The 8th byte (the retired BEAT FLASH, written by
                                        * the lcd2 builds) is read to fit the blob, never used; written 0. The 9th (since 2026-11-19):
                                        * PAUSE LEVEL as -dBFS (core/jank_core.h pause_db) */
    size_t n = sizeof u;
    esp_err_t e = nvs_get_blob(h, KEY_USB, u, &n);
    if (e == ESP_OK && n >= 2u && u[0] <= JUR_USB_HOST && u[1] <= JUR_SRC_LINK && (n < 3u || u[2] <= JK_AUTOBAR_ALWAYS) && (n < 4u || u[3] <= 1u)
        && (n < 5u || u[4] <= JCF_STOP) && (n < 6u || u[5] <= 100u) && (n < 7u || u[6] <= 1u)) {
        c->usb = u[0];
        c->source = u[1];
        if (n >= 3u)
            c->autobar = u[2];
        if (n >= 4u)
            c->usbmidi = u[3];
        if (n >= 6u) {
            c->lowconf = u[4];
            c->threshold = u[5];
        }
        if (n >= 7u)
            c->rate = u[6];
        if (n >= 9u && u[8] >= (uint8_t)-JK_PAUSE_DB_MAX && u[8] <= (uint8_t)-JK_PAUSE_DB_MIN)
            c->pause_db = (int8_t)-(int)u[8];
    } else if (e != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "stored USB settings ignored: %s, %u bytes", esp_err_to_name(e), (unsigned)n);
    }
}

/* beat_latency per audio source (core/jank_lat.h); the live value is the computer's until usbrole.c sees another source */
static void load_lat(nvs_handle_t h, struct jk_cfg *c)
{
    uint8_t b[JLA_PACKED];
    size_t n = sizeof b;
    esp_err_t e = nvs_get_blob(h, KEY_LAT, b, &n);
    if (e == ESP_OK && jla_unpack(&c->lat, b, n) != 0)
        ESP_LOGW(TAG, "stored latencies ignored: %u bytes", (unsigned)n);
    else if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND)
        ESP_LOGW(TAG, "stored latencies ignored: %s", esp_err_to_name(e));
    {
        uint8_t t[JLA_TRIM_PACKED];
        n = sizeof t;
        e = nvs_get_blob(h, KEY_TRIM, t, &n);
        if (e == ESP_OK && jla_unpack_trim(&c->lat, t, n) != 0)
            ESP_LOGW(TAG, "stored audio shifts ignored: %u bytes", (unsigned)n);
        else if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND)
            ESP_LOGW(TAG, "stored audio shifts ignored: %s", esp_err_to_name(e));
    }
    jk_lat_select(c, &c->lat_key);
}

void store_load(struct jk_cfg *c)
{
    struct jk_cfg r;
    size_t n = STORED_SIZE;
    nvs_handle_t h;
    jk_cfg_defaults(c);
    esp_err_t e = nvs_open(NS, NVS_READONLY, &h);
    if (e != ESP_OK) {
        if (e != ESP_ERR_NVS_NOT_FOUND)
            ESP_LOGW(TAG, "open: %s", esp_err_to_name(e));
        return;
    }
    e = nvs_get_blob(h, KEY, &r, &n);
    if (e == ESP_OK && n == STORED_SIZE && valid(&r)) {
        memcpy(c, &r, STORED_SIZE);           /* the bench settings keep their defaults */
        jk_cfg_fix_net(c);                    /* the old `net` byte is WI-FI on / off; JANK's is stored_pad's marked bit, else the other one; stored_pad 0 */
    } else if (e != ESP_ERR_NVS_NOT_FOUND)
        ESP_LOGW(TAG, "stored settings ignored: %s, %u bytes", esp_err_to_name(e), (unsigned)n);
    load_usb(h, c);
    {
        uint8_t v = 0;                        /* the USB role was chosen: absent (an older firmware wrote none) is 0 */
        if (nvs_get_u8(h, KEY_USB_SET, &v) == ESP_OK && v <= 1u)
            c->usb_set = v;
    }
    load_lat(h, c);
    nvs_close(h);
}

/* the packed list's buffer (JK_NETS_PACK_MAX, about 1 KB) for one load or save, in PSRAM: internal RAM is short in host mode */
static uint8_t *nets_buf(void) { return heap_caps_malloc(JK_NETS_PACK_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

void store_load_nets(struct jk_nets *s)
{
    size_t n = JK_NETS_PACK_MAX;
    uint8_t *b;
    nvs_handle_t h;
    esp_err_t e;
    jk_nets_init(s);
    b = nets_buf();
    if (!b) {
        ESP_LOGE(TAG, "saved networks: no memory to read them");
        return;
    }
    e = nvs_open(NS, NVS_READONLY, &h);
    if (e == ESP_OK) {
        e = nvs_get_blob(h, KEY_NETS, b, &n);
        if (e == ESP_OK && jk_nets_unpack(s, b, n))
            ESP_LOGW(TAG, "saved networks unreadable, %u bytes: none", (unsigned)n);
        else if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND)
            ESP_LOGW(TAG, "saved networks: %s", esp_err_to_name(e));
        nvs_close(h);
    }
    free(b);
}

esp_err_t store_save_nets(const struct jk_nets *s)
{
    uint8_t *b = nets_buf();
    size_t n = b ? jk_nets_pack(s, b, JK_NETS_PACK_MAX) : 0;
    nvs_handle_t h;
    esp_err_t e = !b ? ESP_ERR_NO_MEM : !n ? ESP_ERR_INVALID_SIZE : nvs_open(NS, NVS_READWRITE, &h);
    if (e == ESP_OK) {
        e = nvs_set_blob(h, KEY_NETS, b, n);
        if (e == ESP_OK)
            e = nvs_commit(h);
        nvs_close(h);
    }
    free(b);
    return e;
}

esp_err_t store_save(const struct jk_cfg *c)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK)
        return e;
    struct jk_cfg w = *c;
    w.stored_pad = jk_cfg_jank_byte(c);        /* JANK's switch in the byte the release kept for nothing (an older build ignores it) */
    e = nvs_set_blob(h, KEY, &w, STORED_SIZE);
    if (e == ESP_OK) {
        const uint8_t u[9] = {c->usb, c->source, c->autobar, c->usbmidi, c->lowconf, c->threshold, c->rate, 0, (uint8_t)-(int)c->pause_db};
        e = nvs_set_blob(h, KEY_USB, u, sizeof u);
    }
    if (e == ESP_OK)
        e = nvs_set_u8(h, KEY_USB_SET, c->usb_set);
    if (e == ESP_OK) {
        uint8_t b[JLA_PACKED];
        e = nvs_set_blob(h, KEY_LAT, b, jla_pack(&c->lat, b, sizeof b));
    }
    if (e == ESP_OK) {
        uint8_t t[JLA_TRIM_PACKED];
        e = nvs_set_blob(h, KEY_TRIM, t, jla_pack_trim(&c->lat, t, sizeof t));
    }
    if (e == ESP_OK)
        e = nvs_commit(h);
    nvs_close(h);
    return e;
}
