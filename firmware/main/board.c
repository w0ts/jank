/* SPDX-License-Identifier: GPL-3.0-only */
/* The boards' pin tables and, in the auto build, which board this is (board.h). The values are the ones board.h held
 * per build until 2026-11-22; their sources stay in the comments. */
#include <stdio.h>
#include "board.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_attr.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

static const char *TAG = "board";

/* the tables of boards with no headphone DAC (JK_DN2_DAC, usb_host_mode.h): none, every pin -1 */
#if JK_DN2_DAC
#define BOARD_NO_DAC .dac = 0, .dac_sda = -1, .dac_scl = -1, .dac_rst = -1, .dac_bck = -1, .dac_ws = -1, .dac_din = -1, .dac_mclk_low = -1, \
                     .dac_i2c_addr = -1, .dac_i2s_port = -1,
#else
#define BOARD_NO_DAC
#endif

#if CONFIG_JANK_BOARD_XIAO || CONFIG_JANK_BOARD_AUTO
/* Seeed XIAO ESP32S3. D6 = GPIO43 for MIDI data, the board's 3V3 pad the source; the module has 499 ohm in series on D6
 * (v1.2 schematic, R6): MIDI current about 2.3 mA (docs/boards.md). The button is BOOT, the LED the single yellow one
 * (GPIO21, active low). No CC chip, no 5 V of its own, no line in: USB host mode through an OTG adapter with self-powered
 * gear. Bench outputs (midi.c): D1 = GPIO2 changes level on every MIDI clock, D0 = GPIO1 goes high with each start
 * (docs/midi.md). The UI bench (JANK_UI_BENCH): a 128 x 64 I2C OLED on D4 = GPIO5 SDA / D5 = GPIO6 SCL, UP D3 = GPIO4,
 * DOWN D8 = GPIO7, YES D9 = GPIO8, NO D10 = GPIO9 or BOOT. The LINE IN bench (JANK_LINEIN_BENCH): pad D3 = GPIO4
 * (ADC1_CH3) through a bias network (docs/linein.md), no cell, no plug detect. */
static DRAM_ATTR const struct board XIAO = {
    .name = "xiao", .model = "XIAO",
    .button_gpio = 0, .button_active_low = 1,
    .led_rgb_gpio = -1, .led_mono_gpio = 21, .led_count = 1,
    .midi_tx_gpio = 43, .midi_source_gpio = -1, .midi_tx_more = {-1, -1}, .midi_tx_invert = 0, .midi_tx_drive = -1,
    .bench_clk_gpio = 2, .bench_rst_gpio = 1,
    .clk_gpio = -1, .rst_gpio = -1, .v5_en_gpio = -1,
#if CONFIG_JANK_UI_BENCH
    .i2c_sda_gpio = 5, .i2c_scl_gpio = 6,
    .btn_up_gpio = 4, .btn_down_gpio = 7, .btn_yes_gpio = 8, .btn_no2_gpio = 9, .oled = 1,
#else
    .i2c_sda_gpio = -1, .i2c_scl_gpio = -1,
    .btn_up_gpio = -1, .btn_down_gpio = -1, .btn_yes_gpio = -1, .btn_no2_gpio = -1, .oled = 0,
#endif
    .lcd = 0, .lcd_mosi_gpio = -1, .lcd_sclk_gpio = -1, .lcd_cs_gpio = -1, .lcd_dc_gpio = -1, .lcd_rst_gpio = -1, .lcd_bl_gpio = -1,
    .cc_scl_gpio = -1, .cc_sda_gpio = -1, .cc_int_gpio = -1,
    .host_en_gpio = -1, .vbus_sense_gpio = -1, .line_detect_gpio = -1, .pump_gpio = -1,
    .usbport_tusb320 = 0, .usbport_moaudius = 0,
    .bridge_slots_psram = 1,              /* (2026-11-22: with both boards' drivers in one image the 30 KB no longer fit in
                                             internal RAM: ui_start failed with ESP_ERR_NO_MEM, measured with `diag`) */
    .host_audio = 0,                      /* host mode: no audio client, no beat tracker: the Digitone and the Launchpad together need the RAM
                                             (the second one's claim failed with ESP_ERR_NO_MEM, 2026-11-24); the tracker did not run there anyway */
#if CONFIG_JANK_LINEIN_BENCH
    .has_linein = 1, .linein_gpio = 4,
#else
    .has_linein = 0, .linein_gpio = -1,
#endif
    .linesense_gpio = -1, .cell_gpio = -1, .cell_div = 1, .cell_empty_mv = 0,
    BOARD_NO_DAC
};
#endif

#if CONFIG_JANK_BOARD_LCD2 || CONFIG_JANK_BOARD_AUTO
/* Waveshare ESP32-S3-LCD-2 (sku 30306, ESP32-S3R8, 16 MB flash) on the jank moaudius, pins from the LCD-2's schematic and
 * hardware/jank-moaudius/parts.py (docs/lcd2.md has the sources and what is not verified). The screen: 240 x 320 ST7789 on
 * SPI, landscape (lcd.c); LCD_RST is GPIO0 through R16 "NC/0R" (the panel is reset by command); backlight GPIO1 high.
 * YES is BOOT and GPIO16, NO is GPIO21; MIDI OUT 1 GPIO13 (J16.8) and OUT 2 GPIO9 (J16.12) from one UART TX, inverted (AO3400A sinks: the
 * line idles low). HOST_EN 17 only through usbport_moaudius.c; VBUS_SENSE 10 (10 k / 15 k: 3.0 V at 5 V); LIN_DET 18 (high =
 * a plug); LINE IN node A GPIO7 (ADC1_CH6), node B GPIO8 (not sampled yet); the cell on BAT_ADC GPIO5 (R19 200 k / R20
 * 100 k: a third); V5_EN 4, CLK 15, RST 2 (power.c drives them at boot). Bridge slots in PSRAM: internal DRAM is full. */
static DRAM_ATTR const struct board LCD2 = {
    .name = "lcd2", .model = "LCD2",
    .button_gpio = 0, .button_active_low = 1, .button_is_yes = 1,   /* BOOT is YES (right): the User, 2026-12-04 */
    .led_rgb_gpio = -1, .led_mono_gpio = -1, .led_count = 0,
    .midi_tx_gpio = 13, .midi_source_gpio = -1, .midi_tx_more = {9, -1}, .midi_tx_invert = 1, .midi_tx_drive = -1,
    .bench_clk_gpio = -1, .bench_rst_gpio = -1,
    .clk_gpio = 15, .rst_gpio = 2, .v5_en_gpio = 4,
    .i2c_sda_gpio = -1, .i2c_scl_gpio = -1,
    .btn_up_gpio = 11, .btn_down_gpio = 6, .btn_yes_gpio = 16, .btn_no2_gpio = 21, .oled = 0,
    .lcd = 1, .lcd_mosi_gpio = 38, .lcd_sclk_gpio = 39, .lcd_cs_gpio = 45, .lcd_dc_gpio = 42, .lcd_rst_gpio = -1, .lcd_bl_gpio = 1,
    .cc_scl_gpio = -1, .cc_sda_gpio = -1, .cc_int_gpio = -1,
    .host_en_gpio = 17, .vbus_sense_gpio = 10, .line_detect_gpio = 18, .pump_gpio = -1,
    .usbport_tusb320 = 0, .usbport_moaudius = 1, .bridge_slots_psram = 1, .host_audio = 1,
    .has_linein = 1, .linein_gpio = 7, .linesense_gpio = 8,
    .cell_gpio = 5, .cell_div = 3, .cell_empty_mv = 3300,
    BOARD_NO_DAC
};
#endif

#if CONFIG_JANK_BOARD_AUTO
/* "ESP32-S3-N16R8 MINI" (NICE!MCU, Type-C, BOOT + RESET, a red power LED, one RGB LED), a bare board like the XIAO with a
 * TLV320DAC3100 headphone DAC (Adafruit 6309) wired 2026-12-10, pins from the maker's drawing, owner-approved (docs/dn2-dac.md
 * section 1.4): I2C SDA GPIO21, SCL GPIO18 (the DAC board's 10 k pull-ups to its own 3.3 V), address 0x18; I2S BCK GPIO13,
 * WSEL GPIO15, DIN GPIO17; RST GPIO42 (the 8-pin edge lands on the right outer column when the boards are stacked back to back, docs/dn2-dac.md 1.4; 10 k pull-up on the DAC board; driven low at every start, board_init); the DAC's MCLK on
 * GPIO11, held low (never clocked: the PLL runs from BCLK); SPK- / SPK+ not connected (the speaker amplifier stays off), VIN from
 * the VIN pad. Measured 2026-11-30: ESP32-S3 QFN56 v0.2,
 * 16 MB quad flash (JEDEC b3 4018), 8 MB PSRAM, MAC 8c:45:98:8d:07:54; the RGB LED is a WS2812 on GPIO48 (seen lit by a
 * bit-banged frame, colour order GRB by the owner's report). Everything else is the XIAO's: BOOT is the button, MIDI TX
 * is the XIAO's GPIO43 as an UNCONNECTED placeholder (nothing is wired to it), no bench or UI pins, no USB power switch of its
 * own (the DAC plays the Digitone's stream in USB host mode: whether this board's host mode works is not measured yet). */
static DRAM_ATTR const struct board N16R8 = {
    .name = "n16r8", .model = "N16R8",
    .button_gpio = 0, .button_active_low = 1,
    .led_rgb_gpio = 48, .led_mono_gpio = -1, .led_count = 1,
    .midi_tx_gpio = 43, .midi_source_gpio = -1, .midi_tx_more = {-1, -1}, .midi_tx_invert = 0, .midi_tx_drive = -1,
    .bench_clk_gpio = -1, .bench_rst_gpio = -1,
    .clk_gpio = -1, .rst_gpio = -1, .v5_en_gpio = -1,
    .i2c_sda_gpio = -1, .i2c_scl_gpio = -1,
    .btn_up_gpio = -1, .btn_down_gpio = -1, .btn_yes_gpio = -1, .btn_no2_gpio = -1, .oled = 0,
    .lcd = 0, .lcd_mosi_gpio = -1, .lcd_sclk_gpio = -1, .lcd_cs_gpio = -1, .lcd_dc_gpio = -1, .lcd_rst_gpio = -1, .lcd_bl_gpio = -1,
    .cc_scl_gpio = -1, .cc_sda_gpio = -1, .cc_int_gpio = -1,
    .host_en_gpio = -1, .vbus_sense_gpio = -1, .line_detect_gpio = -1, .pump_gpio = -1,
    .usbport_tusb320 = 0, .usbport_moaudius = 0,
    .bridge_slots_psram = 1, .host_audio = 0,   /* as the XIAO: the same internal RAM (octal PSRAM, no more RAM than it) */
    .has_linein = 0, .linein_gpio = -1, .linesense_gpio = -1, .cell_gpio = -1, .cell_div = 1, .cell_empty_mv = 0,
#if JK_DN2_DAC
    .dac = 1, .dac_sda = 21, .dac_scl = 18, .dac_rst = 42, .dac_bck = 13, .dac_ws = 15, .dac_din = 17, .dac_mclk_low = 11,
    .dac_i2c_addr = 0x18, .dac_i2s_port = 0,
#endif
};
#endif

#if CONFIG_JANK_BOARD_MINI22
/* jank mini 2.2 (ESP32-S3-WROOM-1U-N8R2), from hardware/mini2/parts.py and README.md on hw/mini2.2 (2026-11-15): NO = BOOT
 * (SW1), two WS2812B-2020 on GPIO35, the D-pad 10 / 37 / 36 to GND, the screen J10 on I2C SCL 11 / SDA 12 (R60 / R61 10 k),
 * MIDI OUT 1 UART GPIO21 (68 ohm sinks, drive 3), U17 TUSB320LI at 0x47 on the same I2C with INT_N 39, HOST_EN 42, VBUS
 * sense 38 (R88 22 k / R89 33 k), LINE IN plug switch 16 (low = no plug), LINE IN GPIO9 (ADC1_CH8), the cell GPIO4 (ADC1_CH3,
 * R10 / R11 100 k / 100 k), empty at ~3.3 V (the TPS63802). */
static DRAM_ATTR const struct board MINI22 = {
    .name = "mini22", .model = "MINI 2.2",
    .button_gpio = 0, .button_active_low = 1,
    .led_rgb_gpio = 35, .led_mono_gpio = -1, .led_count = 2,
    .midi_tx_gpio = 21, .midi_source_gpio = -1, .midi_tx_more = {-1, -1}, .midi_tx_invert = 0, .midi_tx_drive = 3,
    .bench_clk_gpio = -1, .bench_rst_gpio = -1,
    .clk_gpio = -1, .rst_gpio = -1, .v5_en_gpio = -1,
    .i2c_sda_gpio = 12, .i2c_scl_gpio = 11,
    .btn_up_gpio = 10, .btn_down_gpio = 37, .btn_yes_gpio = 36, .btn_no2_gpio = -1, .oled = 1,
    .lcd = 0, .lcd_mosi_gpio = -1, .lcd_sclk_gpio = -1, .lcd_cs_gpio = -1, .lcd_dc_gpio = -1, .lcd_rst_gpio = -1, .lcd_bl_gpio = -1,
    .cc_scl_gpio = 11, .cc_sda_gpio = 12, .cc_int_gpio = 39,
    .host_en_gpio = 42, .vbus_sense_gpio = 38, .line_detect_gpio = 16, .pump_gpio = -1,
    .usbport_tusb320 = 1, .usbport_moaudius = 0, .bridge_slots_psram = 0, .host_audio = 1,
    .has_linein = 1, .linein_gpio = 9, .linesense_gpio = -1,
    .cell_gpio = 4, .cell_div = 2, .cell_empty_mv = 3300,
    BOARD_NO_DAC
};
#endif

#if CONFIG_JANK_BOARD_XIAO || CONFIG_JANK_BOARD_AUTO
DRAM_ATTR const struct board *g_board = &XIAO;
#elif CONFIG_JANK_BOARD_LCD2
DRAM_ATTR const struct board *g_board = &LCD2;
#elif CONFIG_JANK_BOARD_MINI22
DRAM_ATTR const struct board *g_board = &MINI22;
#else
#error "no board chosen"
#endif

static const char *s_how = "built for it";
DRAM_ATTR int8_t g_vbus_sense_gpio = -1;

/* VBUS sense is on the PCB (the moaudius's 10 k / 15 k divider on GPIO10); the bare LCD-2 leaves the pin open, and then USB
 * never showed itself to a computer (usb.c's VBUS monitor kept the D+ pull-up off: the User, 2026-12-04, "jank does not
 * appear for the manager"). A pin that follows the internal pull-up and then the pull-down has nothing on it: no VBUS sense,
 * and the unit acts as a board with no port chip (usbport_moaudius.c does not open; usbrole's host-then-device rounds, as on
 * the XIAO). With the PCB the 15 k to GND holds the pin against the ~45 k pulls.
 * The pull-up's level is read by the ADC, not as a digital input: a PCB unit on its cell with the LCD-2's USB-C on the ESP socket
 * (its VBUS open: the host set-up) puts the pin near 0.8 V with the pull-up, at the digital input's threshold. Read as high, the
 * unit took itself for a bare LCD-2: no HOST_EN, the gear never attached, host and device stacks in rounds (the jank001,
 * 2026-12-11). By the ADC: open is above SENSE_OPEN_MV (the bare pin sits at 3.3 V), the PCB on its cell well under 1 V; a
 * computer on the PCB reads high on both pulls (5 V through the divider), so it never passes for open. */
#define SENSE_OPEN_MV 2500
#define SENSE_MAGIC 0x4A534E53u
static RTC_NOINIT_ATTR uint32_t s_sense_magic;
static RTC_NOINIT_ATTR int16_t s_sense_mv[2];      /* this start's and the one before's pull-up level, mV (-1: not read) */
static RTC_NOINIT_ATTR int8_t s_sense_pcb[2];      /* and what they decided: 1 the PCB, 0 open, -1 no sense pin */

/* the pin's level with the internal pull-up, by ADC1 (12 dB: up to ~3.1 V, a full scale reads as 3300); -1 if the ADC did not open */
static int sense_mv_pulled_up(int pin)
{
    adc_oneshot_unit_handle_t u = NULL;
    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = ADC_UNIT_1};
    adc_oneshot_chan_cfg_t ccfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    adc_unit_t unit;
    adc_channel_t ch;
    int raw = -1;
    if (adc_oneshot_io_to_channel(pin, &unit, &ch) != ESP_OK || unit != ADC_UNIT_1 || adc_oneshot_new_unit(&ucfg, &u) != ESP_OK)
        return -1;
    if (adc_oneshot_config_channel(u, ch, &ccfg) == ESP_OK && gpio_pullup_en((gpio_num_t)pin) == ESP_OK) {
        esp_rom_delay_us(200);
        if (adc_oneshot_read(u, ch, &raw) != ESP_OK)
            raw = -1;
    }
    (void)gpio_pullup_dis((gpio_num_t)pin);
    (void)adc_oneshot_del_unit(u);
    return raw < 0 ? -1 : raw * 3300 / 4095;
}

static void sense_note(int mv, int pcb)
{
    if (s_sense_magic != SENSE_MAGIC) {
        s_sense_magic = SENSE_MAGIC;
        s_sense_mv[0] = -1;
        s_sense_pcb[0] = -1;
    }
    s_sense_mv[1] = s_sense_mv[0];
    s_sense_pcb[1] = s_sense_pcb[0];
    s_sense_mv[0] = (int16_t)mv;
    s_sense_pcb[0] = (int8_t)pcb;
}

void board_sense_text(char *out, size_t cap)
{
    if (s_sense_magic != SENSE_MAGIC)
        snprintf(out, cap, "pcb_sense=none\n");
    else
        snprintf(out, cap, "pcb_sense=now:%dmV,%s,before:%dmV,%s\n", s_sense_mv[0], s_sense_pcb[0] > 0 ? "pcb" : s_sense_pcb[0] == 0 ? "open" : "-",
                 s_sense_mv[1], s_sense_pcb[1] > 0 ? "pcb" : s_sense_pcb[1] == 0 ? "open" : "-");
}

static void vbus_sense_check(void)
{
    int pin = g_board->vbus_sense_gpio;
    gpio_config_t c = {.pin_bit_mask = 1ull << (pin < 0 ? 0 : pin), .mode = GPIO_MODE_INPUT, .pull_down_en = GPIO_PULLDOWN_ENABLE};
    int up_mv, down;
    g_vbus_sense_gpio = (int8_t)pin;
    if (pin < 0) {
        sense_note(-1, -1);
        return;
    }
    up_mv = sense_mv_pulled_up(pin);
    if (gpio_config(&c) != ESP_OK) {
        sense_note(up_mv, 1);
        return;
    }
    esp_rom_delay_us(200);
    down = gpio_get_level((gpio_num_t)pin);
    c.pull_down_en = GPIO_PULLDOWN_DISABLE;
    if (gpio_config(&c) != ESP_OK)
        ESP_LOGE(TAG, "VBUS sense pin %d: pulls not released", pin);
    if (up_mv >= SENSE_OPEN_MV && !down) {
        g_vbus_sense_gpio = -1;
        ESP_LOGI(TAG, "VBUS sense pin %d open (%d mV pulled up; no PCB): not used", pin, up_mv);
    } else {
        ESP_LOGI(TAG, "VBUS sense pin %d: the PCB (%d mV pulled up, %d pulled down)", pin, up_mv, down);
    }
    sense_note(up_mv, g_vbus_sense_gpio >= 0);
}

const char *board_how(void)
{
    return s_how;
}

#if JK_DN2_DAC
/* A pin driven low for good (the level is set before the pin becomes an output: no high glitch). */
static void pin_low(int pin)
{
    if (pin < 0)
        return;
    gpio_config_t c = {.pin_bit_mask = 1ull << pin, .mode = GPIO_MODE_OUTPUT};
    gpio_set_level((gpio_num_t)pin, 0);
    if (gpio_config(&c) != ESP_OK || gpio_set_level((gpio_num_t)pin, 0) != ESP_OK)
        ESP_LOGE(TAG, "DAC pin %d: not driven low", pin);
}

/* The headphone DAC's first action at every start, before any I2C or I2S: its RST low (after a restart or an update the DAC is held in
 * reset until dn2dac_start runs the sequence), its MCLK pin low for good. Boards with no DAC: nothing. */
static void dac_hold(void)
{
    if (!g_board->dac)
        return;
    pin_low(g_board->dac_rst);
    pin_low(g_board->dac_mclk_low);
}
#else
static void dac_hold(void) {}
#endif

#if CONFIG_JANK_BOARD_AUTO
/* The ESP32-S3 has no board id: the boards differ only in the parts around it, and the flash chip says what it is with no pin
 * touched. The N16R8 MINI has a 16 MB chip with JEDEC id b3 4018 (measured 2026-11-30); the LCD-2 a 16 MB W25Q128 (docs/lcd2.md,
 * its schematic U5; its id is NOT measured yet, the unit has not arrived); the XIAO 8 MB (measured 2026-11-22: GigaDevice
 * c8 4017). So: the N16R8's exact id first, else 16 MB or more is the LCD-2, else the XIAO. A vendor changing the flash chip on
 * a board would mis-detect it (the overrides are a later step). (A first version probed the LCD-2's motion sensor on GPIO47 /
 * 48; on the XIAO that hung the start, measured 2026-11-22.) A XIAO "Plus" (16 MB) would be taken for the LCD-2. */
#define FLASH_ID_N16R8 0xb34018u
void board_init(void)
{
    uint32_t flash = 0, id = 0;
    if (esp_flash_get_physical_size(NULL, &flash) != ESP_OK)
        flash = 0;
    if (esp_flash_read_id(NULL, &id) != ESP_OK)
        id = 0;
    if (id == FLASH_ID_N16R8) {
        g_board = &N16R8;
        s_how = "flash id b3 4018";
    } else if (flash >= 16u * 1024u * 1024u) {
        g_board = &LCD2;
        s_how = "flash 16 MB";
    } else {
        g_board = &XIAO;
        s_how = flash ? "flash 8 MB" : "default";
    }
    dac_hold();                         /* the headphone DAC's first action: before any I2C or I2S */
    ESP_LOGI(TAG, "%s (%s; flash %lu MB, id %06lx)", g_board->name, s_how, (unsigned long)(flash >> 20), (unsigned long)id);
    vbus_sense_check();
}
#else
void board_init(void)
{
    dac_hold();
    ESP_LOGI(TAG, "%s (built for it)", g_board->name);
    vbus_sense_check();
}
#endif
