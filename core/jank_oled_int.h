/* SPDX-License-Identifier: GPL-3.0-only */
/* Inside the OLED UI (jank_oled.h): the drawing primitives, JavaScript's rounding and number text, the menus' tables. */
#ifndef JANK_OLED_INT_H
#define JANK_OLED_INT_H
#include "jank_oled.h"

/* JavaScript's Math.round: the nearest integer, halves up (toward +infinity) */
double jo_round(double x);
static inline int jo_iround(double x) { return (int)jo_round(x); }
static inline double jo_clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int jo_clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
/* JavaScript's Number.prototype.toFixed(digits) for |x| < 1e21: the exact value, halves away from zero */
void jo_fixed(double x, int digits, char *out, size_t cap);
/* the ABOUT screen: its JO_ABOUT_ROWS rows as text, and how many show at once (JO_ABOUT_VIS_OLED, JO_ABOUT_VIS_LCD2) */
#define JO_ABOUT_ROWS 13
#define JO_ABOUT_VIS_OLED 5
#define JO_ABOUT_VIS_LCD2 9
#define JO_ABOUT_VIS_TEXT 6             /* the DN2's text page (jank_oled_text.h): a title and 6 rows */
struct jo_about_row {
    char label[16];                 /* drawn at the left */
    char val[32];                   /* drawn right aligned; "-" when not known */
};
void jo_about_rows(const struct jo_ctx *c, struct jo_about_row rows[JO_ABOUT_ROWS]);
/* the rows a press moves ABOUT by: the layout's page, at most the text page's while c->text_view */
int jo_about_vis(const struct jo_ctx *c);

/* the bottom status line's items (HOME): the Link peers, then Wi-Fi quality as Optimist's Wi-Fi page shows it; a bad one is drawn inverted */
#define JO_STATUS_CYCLE_MS 2000u        /* one item at a time, 2 s each */
#define JO_STATUS_MAX 4
struct jo_status {
    char t[24];
    uint8_t bad;
};
int jo_status_items(const struct jo_ctx *c, struct jo_status it[JO_STATUS_MAX]);

/* The grid the primitives draw on: the OLED's 128 x 64, or the lcd2 layout's 320 x 240 for the one call of jo_draw_lcd2 (the emulator's
 * W and H, set per draw). Both are bit-per-pixel in the page layout, byte (y >> 3) * width + x. jo_fine is set with the lcd2 grid: the text is the
 * 5 x 7 face doubled with Scale2x (10 x 14, 12 px advance) and jo_icon2 draws an icon doubled the same way. */
extern int jo_gw, jo_gh, jo_fine;

/* the pixels: v 1 lit, 0 dark; outside the screen: nothing */
void jo_px(uint8_t *fb, int x, int y, int v);
void jo_rect(uint8_t *fb, int x, int y, int w, int h, int v);
void jo_frame(uint8_t *fb, int x, int y, int w, int h, int v);
void jo_xor_col(uint8_t *fb, int x, int y0, int y1);
void jo_xor_px(uint8_t *fb, int x, int y);
static inline int jo_get(const uint8_t *fb, int x, int y) { return (fb[(y >> 3) * jo_gw + x] >> (y & 7)) & 1; }

/* the ink plane of the draw in progress (jo_draw_lcd2): tag marks the pixels that are LIT right now inside a box, so it is called after the
 * element is drawn; untag clears a box (under an overlay). No plane: nothing happens */
void jo_ink_begin(const uint8_t *fb, uint8_t *ink);
void jo_ink_begin_kept(const uint8_t *fb, uint8_t *ink);   /* ink: the plane the last frame drew (or cleared since): only its tags are cleared */
void jo_ink_end(void);
void jo_tag(int id, int x, int y, int w, int h);
void jo_untag(int x, int y, int w, int h);
void jo_ink_lit_only(void);               /* the ink only on lit pixels (a tick XOR-ed through a fill unlights some) */

/* the 5 x 7 font, scaled by sc: narrow . : , (3 px), space 4 px, the rest 6 px (jo_fine: 6, 8 and 12 px) */
int jo_text_w(const char *s, int sc);
void jo_text(uint8_t *fb, const char *s, int x, int y, int sc, int v);
void jo_text_r(uint8_t *fb, const char *s, int xr, int y, int sc, int v);
void jo_text_c(uint8_t *fb, const char *s, int y, int sc, int v);
/* rows of '#' / '.' as an icon at x, y: lit pixels only */
void jo_icon(uint8_t *fb, const char *const *rows, int n, int x, int y);
/* the same rows doubled with Scale2x (2 x the width and height), lit pixels only */
void jo_icon2(uint8_t *fb, const char *const *rows, int n, int x, int y);
void jo_icon2p(uint8_t *fb, const char *const *rows, int n, int x, int y);   /* plain 2 x 2 blocks, no Scale2x */

/* the menus */
#define JO_MENU_ITEMS 10
#define JO_MENU_ITEMS_LCD2 11
#define JO_VISIBLE 6
#define JO_SETUP 3
enum jo_item_kind { JO_ITEM_SUB, JO_ITEM_EDIT, JO_ITEM_NET, JO_ITEM_INFO };
struct jo_item {
    const char *name;
    uint8_t kind, ref;                    /* the SUB's index, or the EDIT's field */
};
extern const struct jo_item jo_menu[JO_MENU_ITEMS];
extern const struct jo_item jo_menu_lcd2[JO_MENU_ITEMS_LCD2];          /* the lcd2 layout's: 11 items */
const struct jo_item *jo_menu_of(int lcd2, int *n);                     /* the layout's menu and its length */
/* the value a menu row shows on its right ("" none): the setting's short name, the battery's percent */
void jo_menu_value(const struct jo_ctx *c, int lcd2, const struct jo_item *it, char *out, size_t cap);

struct jo_spec {
    const char *title;
    const char *const *opts;              /* a list of choices (value = index), else a number lo..hi in steps */
    uint8_t nopts;
    int lo, hi, step;
    const char *unit;
    uint8_t live, repick;                 /* applied at every step; YES on the same value applies it again */
    const char *const (*help)[2];         /* per choice, or one pair for a number */
};
const struct jo_spec *jo_spec(enum jo_field f);                       /* the OLED layout's */
const struct jo_spec *jo_spec_l(enum jo_field f, int lcd2);            /* lcd2: its own AUTO BAR and SOURCE, and USB MIDI CLOCK */
int jo_spec_get(enum jo_field f, const struct jo_ctx *c);              /* by c->layout_lcd2 */
void jo_edit_text(const struct jo_spec *sp, int v, char *out, size_t cap);
void jo_help_of(const struct jo_spec *sp, int v, const char **h1, const char **h2);

struct jo_sub {
    const char *title;
    uint8_t n;                            /* the lcd2 layout's rows */
    uint8_t n_oled;                       /* the OLED layout's: the first n_oled (PAUSE LEVEL is the colour layout's only) */
    uint8_t rows[5];                      /* enum jo_field */
};
extern const struct jo_sub jo_subs[3];
int jo_sub_rows(const struct jo_sub *s, int lcd2);                      /* the rows the layout lists */
/* the value a sub-menu row shows on its right: the edit's text, LOW CONFIDENCE as STOP / RUN */
void jo_sub_value(const struct jo_ctx *c, enum jo_field f, int lcd2, char *out, size_t cap);

/* the NETWORK screen's rows for the network's mode */
enum jo_net_act { JO_ACT_NONE = 0, JO_ACT_MODE, JO_ACT_GROUP, JO_ACT_SSID, JO_ACT_PASS, JO_ACT_APPASS, JO_ACT_APNAME, JO_ACT_STATUS, JO_ACT_JANK, JO_ACT_USBNET };
struct jo_net_row {
    const char *name;
    char val[JO_TEXT_MAX + 8];
    uint8_t act;
    const char *help[2];
    char h[2][24];                       /* a help line made for the row (the JANK row's reasons) */
};
static inline int jo_net_jank(const struct jo_ctx *c) { return c->net.jank_known ? c->net.jank_on != 0 : c->net.mode == JO_NET_JANK; }
#define JO_NET_PAGES 3                                              /* 0 WI-FI, 1 JANK, 2 USB ETH */
int jo_net_rows(const struct jo_ctx *c, int page, struct jo_net_row rows[4]);   /* the rows of one of the three screens */
const char *jo_net_title(int page);                                 /* "WI-FI" / "JANK" / "USB ETH" */
const char *jo_net_pageno(int page);                                /* "1/3" .. "3/3": the title's right side */

extern const char *const jo_rates_short[5];
extern const char *const jo_net_short[4];
extern const char *const jo_wifi_short[4];
extern const char *const jo_lt_short[3];
extern const char *const jo_usb_names[2];
extern const char *const jo_autobar_short[3];
extern const char *const jo_off_on_names[2];                           /* ON, OFF: USB MIDI CLOCK */

/* shared by the lcd2 layout's screens (jank_oled_lcd2.c) and the OLED's (jank_oled_draw.c) */
void jo_fit(const char *s, int w, char *out, size_t cap);
#endif
