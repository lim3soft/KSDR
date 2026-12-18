#include "receiver.h"
#include "fm_preset.h"
#include "portal.h"
#include "lora.h"
#include "digital.h"
#include "recorder.h"
#include "rtl_tcp.h"
#include "esp_app_desc.h"
#include "esp_rtl_sdr.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_partition.h"
#include "ksdiy_lvgl_port.h"
#include "nvs.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>

enum { BG=0x0B1018, PANEL=0x141D2A, ACCENT=0x00C8FF, ACTIVE=0x00E5A0,
       WARN=0xFFB020, ERROR=0xFF5252, TEXT=0xE6EDF5, DIM=0x8292A6 };
enum { MAX_W=800, PLOT_H_MAX=400 };
typedef enum { CLOSE, KEYPAD, MODE, FM_EXACT, FM_PRESET, BAND, MEM, TOOLS, DIAG, DOWN, UP, MUTE, ZOOM,
               SIM, RETRY, RECALL, ROTATE, REBOOT, FILTER, PALETTE, PEAK, AVERAGE, LAYOUT, ABOUT, NETWORK, PORTAL_ON, PORTAL_OFF, WEB_TUNE_ON, WEB_TUNE_OFF,
               JOIN, FORGET, FORGET_CONFIRM, WIFI_OFF, WIFI_SCAN, WIFI_RESCAN, WIFI_SAVED, RECORD, REC_AUDIO, REC_RAW, REC_STOP, PORTRAIT, LANDSCAPE, DIGITAL_MENU, LORA_MENU, LORA_MONITOR_ACTION, LORA_SWEEP_ACTION,
               LORA_STOP_ACTION, LORA_KEYS, LORA_KEYS_SAVE, LORA_KEYS_CLEAR, DIGITAL_STOP_ACTION, SCANNER, SCAN_START, SCAN_STOP, STOP_RX, SCREEN_OFF, CHANNEL_NEW, CHANNEL_EDIT, CHANNEL_STORE, CHANNEL_TUNE, CHANNEL_DELETE, CHANNEL_DELETE_CONFIRM, CHANNEL_SCAN, CHANNEL_SCAN_FAV, CHANNEL_CSV, CHANNEL_IMPORT, CHANNEL_EXPORT, REC_CLIP, REC_BROWSE, REC_REFRESH, PANO_START, TCP_MENU, TCP_ON, TCP_OFF, CHANNEL_UPDATE, CHANNEL_PREV, CHANNEL_NEXT, RSP_ROUTE, EXIT_LAUNCHER } action_t;

static lv_obj_t *quick_wfm;
static lv_obj_t *freq, *live, *connection_button, *scanner_button, *details, *footer, *meter, *plot, *axis, *modal, *entry, *hint;
static lv_obj_t *diagnostic, *controls, *mute_button, *zoom_button;
static lv_obj_t *network_note, *rec_note, *net_ssid, *net_psk, *scan_list;
static uint32_t shown_scan;
static lv_obj_t *recordings_list;
static char recording_names[REC_FILES_MAX][REC_NAME_MAX];
static uint32_t recordings_revision;
static lv_obj_t *range_fields[3];
static uint32_t range_start = 87500000, range_stop = 108000000, range_step = 100000;
static uint32_t scan_channel, scan_tuned, scan_since, scan_last_signal;
static bool scanning, scan_holding, scan_continuous, lora_continuous;
static bool scan_saved, scan_favourites;
#define PANO_POINTS 160
static lv_obj_t *pano_chart, *pano_note;
static lv_chart_series_t *pano_series;
static int32_t pano_levels[PANO_POINTS];
static uint32_t pano_start, pano_stop, pano_frequency, pano_previous, pano_rate, pano_since;
static unsigned pano_slices, pano_index;
static unsigned scan_index, channel_index, channel_page;
#define CHANNEL_PAGE_SIZE 8
static bool channel_favourite;
static lv_obj_t *channel_name;
static receiver_channel_t channel_draft;
static bool display_off, power_key_ready;
#define DISPLAY_BRIGHTNESS 200
static const char *scan_message;
static lv_obj_t *lora_note, *lora_payload, *digital_note, *digital_data, *lora_bw, *lora_sf, *lora_polarity;
static lv_obj_t *lora_app_key, *lora_network_key, *lora_counter;
static bool lora_inverted;
static unsigned lora_bandwidth_index, lora_spread_index;
static const char *const digital_names[DIGITAL_COUNT] = {
    "Off", "APRS", "DMR", "NXDN 4800", "NXDN 9600", "YSF / C4FM", "D-STAR", "P25 Phase 1"
};
static portal_scan_result_t ui_scan;
static unsigned next_orientation;
static bool join_from_scan;
static uint16_t logo[104 * 104];
static lv_obj_t *sliders[3], *slider_labels[3];
static uint16_t *pixels;
static unsigned width, plot_h, spec_h, waterfall_h, zoom = 1, palette, layout;
static bool averaging, peak_hold;
static uint16_t backgrounds[MAX_W];
static int line_y[MAX_W], peak_rows[MAX_W];
static float *bins, *display_bins, *peaks;
static uint32_t sequence, center_hz, span_hz;
static unsigned fft_size, prior_volume = 55, unit = 2;
static char input[20];
static int ref_top = -15;
static int floor_db = -105;
static uint32_t last_drawn_center, last_drawn_rate;
static bool refresh_plot;

static const char *const units[] = {"Hz", "kHz", "MHz", "GHz"};
static const unsigned sample_rates[] = {256000, 960000, 1024000, 1536000, 2048000, 2400000};
static const uint64_t multiplier[] = {1, 1000, 1000000, 1000000000};

static void textf(lv_obj_t *obj, const char *format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    lv_label_set_text(obj, text);
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, uint32_t color)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    return obj;
}

static void panel(lv_obj_t *obj, uint32_t color)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, 9, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *row(lv_obj_t *parent, int h, int gap)
{
    lv_obj_t *obj = lv_obj_create(parent);
    panel(obj, BG);
    lv_obj_set_size(obj, lv_pct(100), h);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_pad_column(obj, gap, 0);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return obj;
}

static void do_action(lv_event_t *event);

static lv_obj_t *button(lv_obj_t *parent, const char *text, action_t action, int w, int h)
{
    lv_obj_t *obj = lv_button_create(parent);
    panel(obj, 0x202e40);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x2c465d), LV_STATE_PRESSED);
    lv_obj_set_size(obj, w, h);
    lv_obj_center(label(obj, text, TEXT));
    lv_obj_add_event_cb(obj, do_action, LV_EVENT_CLICKED, (void *)(intptr_t)action);
    return obj;
}

static bool returning_to_launcher;
static void close_modal(void)
{
    returning_to_launcher = false;
    if (pano_chart && pano_previous) receiver_tune(pano_previous);
    pano_chart = pano_note = NULL;
    pano_previous = 0;
    if (modal) lv_obj_delete(modal);
    modal = diagnostic = entry = hint = NULL;
    channel_name = NULL;
    network_note = rec_note = net_ssid = net_psk = scan_list = recordings_list = NULL;
    lora_note = lora_payload = digital_note = digital_data = lora_bw = lora_sf = lora_polarity = NULL;
    lora_app_key = lora_network_key = lora_counter = NULL;
    memset(range_fields, 0, sizeof(range_fields));
}

static lv_obj_t *open_modal(const char *title, unsigned w, unsigned h)
{
    close_modal();
    modal = lv_obj_create(lv_layer_top());
    lv_obj_set_size(modal, lv_pct(100), lv_pct(100));
    panel(modal, 0x000000);
    lv_obj_set_style_bg_opa(modal, LV_OPA_70, 0);
    lv_obj_t *box = lv_obj_create(modal);
    panel(box, PANEL);
    lv_obj_add_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(box, w, h);
    lv_obj_center(box);
    lv_obj_set_style_pad_all(box, 15, 0);
    lv_obj_set_style_pad_row(box, 8, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_t *bar = row(box, 42, 8);
    lv_obj_t *name = label(bar, title, ACCENT);
    lv_obj_set_flex_grow(name, 1);
    button(bar, "Close", CLOSE, 76, 38);
    return box;
}

static void keypad_refresh(void)
{
    textf(entry, "%s  %s", input[0] ? input : "0", units[unit]);
}

static bool keypad_frequency(uint64_t *result)
{
    uint64_t integer = 0, fractional = 0, denominator = 1;
    bool dot = false, have_digit = false;
    for (const char *p = input; *p; p++) {
        if (*p == '.') {
            if (dot) return false;
            dot = true;
        } else {
            unsigned digit = *p - '0';
            if (digit > 9) return false;
            have_digit = true;
            if (dot) {
                if (denominator == 1000000000u) return false;
                fractional = fractional * 10 + digit;
                denominator *= 10;
            } else {
                if (integer > KSDR_MAX_HZ) return false;
                integer = integer * 10 + digit;
            }
        }
    }
    if (!have_digit || integer > KSDR_MAX_HZ) return false;
    *result = integer * multiplier[unit] +
              (fractional * multiplier[unit] + denominator / 2) / denominator;
    return *result >= KSDR_MIN_HZ && *result <= KSDR_MAX_HZ;
}

static void digit_event(lv_event_t *e)
{
    const char *key = lv_event_get_user_data(e);
    size_t len = strlen(input);
    if (!strcmp(key, "OK")) {
        uint64_t value;
        if (keypad_frequency(&value) && receiver_tune((int64_t)value)) close_modal();
        else lv_label_set_text(hint, "Enter a frequency from 500 kHz to 1766 MHz");
        return;
    }
    if (!strcmp(key, "Unit")) unit = (unit + 1) % 4;
    else if (!strcmp(key, "Clear")) input[0] = 0;
    else if (!strcmp(key, "Del")) {
        if (len) input[len - 1] = 0;
    } else if (len + 1 < sizeof(input) && (*key != '.' || !strchr(input, '.'))) {
        input[len] = *key;
        input[len + 1] = 0;
    }
    keypad_refresh();
    lv_label_set_text(hint, "500 kHz - 1766 MHz");
}

static void keypad(void)
{
    static const char *const keys[][4] = {
        {"7", "8", "9", "Del"}, {"4", "5", "6", "Clear"},
        {"1", "2", "3", "Unit"}, {".", "0", "OK", NULL},
    };
    lv_obj_t *box = open_modal("Tune frequency", 386, 392);
    unit = 2;
    input[0] = 0;
    entry = label(box, "", TEXT);
    lv_obj_set_style_text_font(entry, &lv_font_montserrat_32, 0);
    hint = label(box, "500 kHz - 1766 MHz", DIM);
    keypad_refresh();
    for (unsigned i = 0; i < 4; i++) {
        lv_obj_t *r = row(box, 51, 6);
        for (unsigned j = 0; j < 4 && keys[i][j]; j++) {
            lv_obj_t *b = button(r, keys[i][j], CLOSE, 76, 46);
            lv_obj_remove_event_cb(b, do_action);
            lv_obj_add_event_cb(b, digit_event, LV_EVENT_CLICKED, (void *)keys[i][j]);
        }
    }
}

static void mode_click(lv_event_t *e)
{
    unsigned mode = (unsigned)(uintptr_t)lv_event_get_user_data(e);
    receiver_settings_t s;
    receiver_get(&s, NULL);
    s.mode = mode;
    s.bandwidth = mode_bw[mode];
    if (mode != WFM && s.step > 25000) s.step = mode == NFM ? 12500 : 1000;
    receiver_select_analog(&s);
    close_modal();
}

static uint32_t fm_preview;
static void mode_menu(void)
{
    receiver_settings_t s;
    receiver_status_t d;
    receiver_get(&s, &d);
    uint32_t suggested = fm_grid_suggestion(s.frequency);
    if (scanning || d.replay || rtl_tcp_connected() || recorder_busy()) suggested = 0;
    lv_obj_t *box = open_modal("Demodulation", 398, suggested ? 326 : 210);
    fm_preview = suggested;
    if (suggested) {
        label(box, "FM broadcast  |  190 kHz filter", ACCENT);
        char caption[48];
        snprintf(caption, sizeof(caption), "Try WFM at %.3f MHz", suggested / 1e6);
        button(box, caption, FM_PRESET, 320, 46);
        label(box, "100 kHz steps  |  Squelch open", DIM);
    }
    for (unsigned start = 0; start < MODE_COUNT; start += 4) {
        lv_obj_t *r = row(box, 49, 7);
        for (unsigned i = start; i < MODE_COUNT && i < start + 4; i++) {
            lv_obj_t *b = button(r, mode_names[i], CLOSE, 79, 44);
            lv_obj_remove_event_cb(b, do_action);
            lv_obj_add_event_cb(b, mode_click, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        }
    }
}

typedef struct { const char *name; uint32_t frequency; uint8_t mode; uint32_t step; } band_t;
static const band_t bands[] = {
    {"MF  |  AM broadcast", 1000000, AM, 9000}, {"HF  |  Shortwave", 6000000, AM, 5000},
    {"80 m amateur", 3600000, LSB, 1000}, {"40 m amateur", 7100000, LSB, 1000},
    {"20 m amateur", 14200000, USB, 1000}, {"15 m amateur", 21200000, USB, 1000},
    {"10 m amateur", 28400000, USB, 1000}, {"6 m amateur", 50100000, USB, 1000},
    {"FM broadcast", 98800000, WFM, 100000}, {"VHF airband", 118000000, AM, 25000},
    {"2 m amateur", 145500000, NFM, 12500}, {"Marine VHF", 156800000, NFM, 25000},
    {"70 cm amateur", 433500000, NFM, 12500}, {"ADS-B RF  |  1090 MHz", 1090000000, AM, 25000},
};

static void band_click(lv_event_t *e)
{
    const band_t *band = lv_event_get_user_data(e);
    receiver_settings_t s;
    receiver_get(&s, NULL);
    s.mode = band->mode;
    s.bandwidth = mode_bw[band->mode];
    s.step = band->step;
    if (esp_rtl_sdr_normalize_frequency(band->frequency, &s.frequency)) receiver_select_analog(&s);
    close_modal();
}

static void band_menu(void)
{
    lv_obj_t *box = open_modal("Band presets  |  receive only", 426, 412);
    for (unsigned i = 0; i < sizeof(bands) / sizeof(bands[0]); ++i) {
        lv_obj_t *b = button(box, bands[i].name, CLOSE, lv_pct(100), 43);
        lv_obj_remove_event_cb(b, do_action);
        lv_obj_add_event_cb(b, band_click, LV_EVENT_CLICKED, (void *)&bands[i]);
    }
}

static void option_changed(lv_event_t *e)
{
    receiver_settings_t s;
    receiver_get(&s, NULL);
    unsigned opt = lv_dropdown_get_selected(lv_event_get_target(e));
    switch ((intptr_t)lv_event_get_user_data(e)) {
        case 0: {
            if (opt >= sizeof(sample_rates) / sizeof(sample_rates[0])) return;
            s.rate = sample_rates[opt];
            break;
        }
        case 1: s.fft = 512u << opt; break;
        case 2: s.window = opt; break;
        case 3: {
            static const unsigned steps[] = {100, 500, 1000, 5000, 9000, 10000, 12500, 25000, 100000, 1000000};
            s.step = steps[opt];
            break;
        }
        default: return;
    }
    receiver_set(&s);
}

static void option(lv_obj_t *parent, const char *name, const char *items, unsigned value, int kind)
{
    lv_obj_t *r = row(parent, 41, 6);
    lv_obj_set_flex_grow(label(r, name, DIM), 1);
    lv_obj_t *drop = lv_dropdown_create(r);
    lv_obj_set_width(drop, 173);
    lv_dropdown_set_options(drop, items);
    lv_dropdown_set_selected(drop, value);
    lv_obj_add_event_cb(drop, option_changed, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)kind);
}

static void toggle_display(void)
{
    if (!power_key_ready) return;
    bool off = !display_off;
    if (ksdiy_lcd_set_brightness(off ? 0 : DISPLAY_BRIGHTNESS) != ESP_OK) return;
    display_off = off;
    lv_indev_enable(NULL, !off);
    if (!off) lv_obj_invalidate(lv_screen_active());
}

static void tools(void)
{
    receiver_settings_t s;
    receiver_status_t d;
    receiver_get(&s, &d);
    lv_obj_t *box = open_modal("Receiver settings", 422, 420);
    // BSVV consumes its one-shot boot ticket before entering KSDR.
    if (esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "app_index") &&
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL))
        button(box, LV_SYMBOL_HOME "  Return to BSVV Launcher", EXIT_LAUNCHER, 300, 44);
    unsigned rate = 0;
    while (rate + 1 < sizeof(sample_rates) / sizeof(sample_rates[0]) && sample_rates[rate] != s.rate) ++rate;
    unsigned step = s.step == 100 ? 0 : s.step == 500 ? 1 : s.step == 1000 ? 2 : s.step == 5000 ? 3 :
                    s.step == 9000 ? 4 : s.step == 10000 ? 5 : s.step == 12500 ? 6 : s.step == 25000 ? 7 :
                    s.step == 100000 ? 8 : 9;
    option(box, "Sample rate", "256 kSPS\n960 kSPS\n1.024 MSPS\n1.536 MSPS\n2.048 MSPS\n2.400 MSPS", rate, 0);
    option(box, "FFT size", "512\n1024\n2048\n4096", s.fft == 512 ? 0 : s.fft == 1024 ? 1 : s.fft == 2048 ? 2 : 3, 1);
    option(box, "Window", "Hann\nHamming\nBlackman\nRectangular", s.window, 2);
    option(box, "Tuning step", "100 Hz\n500 Hz\n1 kHz\n5 kHz\n9 kHz\n10 kHz\n12.5 kHz\n25 kHz\n100 kHz\n1 MHz", step, 3);
    lv_obj_t *r = row(box, 48, 5);
    button(r, d.simulation ? "Live RF" : "Simulate", SIM, 91, 44);
    button(r, "Retry USB", RETRY, 91, 44);
    button(r, "Diagnostics", DIAG, 108, 44);
    r = row(box, 48, 5);
    button(r, "Palette", PALETTE, 90, 44);
    button(r, peak_hold ? "Peak on" : "Peak off", PEAK, 90, 44);
    button(r, averaging ? "Avg on" : "Avg off", AVERAGE, 90, 44);
    r = row(box, 48, 5);
    button(r, "Layout", LAYOUT, 90, 44);
    button(r, "Display", ROTATE, 103, 44);
    button(r, "About", ABOUT, 87, 44);
    if (power_key_ready) button(r, "Power", SCREEN_OFF, 78, 44);
}

static void restore_plot(void)
{
    if (!pixels) return;
    memset(pixels, 0, width * plot_h * sizeof(*pixels));
    refresh_plot = true;
    lv_obj_invalidate(plot);
}

static void about_menu(void)
{
    lv_obj_t *box = open_modal("About KSDR", 437, 420);
    for (int y = 0; y < 104; y++) {
        for (int x = 0; x < 104; x++) {
            int dx = x - 52, dy = y - 52, radius = dx * dx + dy * dy;
            uint16_t color = 0x10e5;
            if (radius < 47 * 47) color = 0x08d0;
            if (radius >= 42 * 42 && radius < 47 * 47) color = 0x065f;
            if (radius > 33 * 33 && radius < 35 * 35 && (dx < -8 || dy > 10)) color = 0x02f2;
            int line = 52 + (int)(sinf(dx * 0.21f) * 21 * (1 - abs(dx) / 43.0f));
            if (abs(dx) < 37 && abs(y - line) < 3) color = 0xfba3;
            logo[y * 104 + x] = color;
        }
    }
    lv_obj_t *identity = row(box, 108, 11);
    lv_obj_t *mark = lv_canvas_create(identity);
    lv_canvas_set_buffer(mark, logo, 104, 104, LV_COLOR_FORMAT_RGB565);
    lv_obj_t *identity_text = lv_obj_create(identity);
    panel(identity_text, BG);
    lv_obj_set_flex_flow(identity_text, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_grow(identity_text, 1);
    lv_obj_set_height(identity_text, 104);
    lv_obj_set_style_pad_all(identity_text, 4, 0);
    lv_obj_set_style_pad_row(identity_text, 5, 0);
    lv_obj_t *name = label(identity_text, "KSDR", ACCENT);
    lv_obj_set_style_text_font(name, &lv_font_montserrat_32, 0);
    label(identity_text, "KSDIY Software Defined Radio", TEXT);
    textf(label(identity_text, "", DIM), "Version %s", esp_app_get_description()->version);
    label(box, "Developed by", DIM);
    lv_obj_t *authors = row(box, 34, 6);
    label(authors, "9W2RAR", 0xff7518);
    label(authors, "previously known as", TEXT);
    label(authors, "9W3SPY", 0xff7518);
    label(box, "BSVV Team", TEXT);
    label(box, "KSDR and esp-rtl-sdr   |   AGPL-3.0-only", TEXT);
    label(box, "KSDIY BSP / ESP-IDF   |   Apache-2.0", TEXT);
    label(box, "LVGL   |   MIT", TEXT);
    lv_obj_t *refs = label(box, "References: esp-rtl-sdr, OrcSDR, Tab5 SDR, OpenWebRX, SDR++, RTL-SDR Blog V4, libmirisdr (GPL-2.0+). See the source license notices for details.", DIM);
    lv_obj_set_width(refs, lv_pct(100));
}

static void network_menu(void)
{
    lv_obj_t *box = open_modal("Wi-Fi portal", 433, 404);
    network_note = label(box, "", ACCENT);
    lv_obj_set_width(network_note, lv_pct(100));
    lv_obj_t *line = row(box, 47, 8);
    button(line, "Enable portal", PORTAL_ON, 137, 42);
    button(line, "Disable portal", PORTAL_OFF, 137, 42);
    lv_obj_t *note = label(box, "KSDR automatically joins a saved network when Wi-Fi is on.", DIM);
    lv_obj_set_width(note, lv_pct(100));
    label(box, "Hotspot: " KSDR_AP_SSID "   |   " KSDR_AP_PASSWORD, TEXT);
    label(box, "First login: admin / password", TEXT);
    line = row(box, 47, 8);
    button(line, "Allow web tuning", WEB_TUNE_ON, 161, 42);
    button(line, "Monitor only", WEB_TUNE_OFF, 138, 42);
    button(box, "RTL-TCP", TCP_MENU, 116, 42);
    line = row(box, 47, 8);
    button(line, "Scan networks", WIFI_SCAN, 148, 44);
    button(line, "Saved networks", WIFI_SAVED, 153, 44);
    line = row(box, 47, 8);
    button(line, "Enter SSID", JOIN, 137, 42);
    button(line, "Turn Wi-Fi off", WIFI_OFF, 137, 42);
}

static lv_obj_t *create_keyboard(lv_obj_t *parent, int32_t height)
{
    lv_obj_t *keyboard = lv_keyboard_create(parent);
    lv_obj_set_size(keyboard, lv_pct(100), height);
    // The BSP theme font lacks the LV_SYMBOL glyphs used by the keyboard.
    lv_obj_set_style_text_font(keyboard, &lv_font_montserrat_16, LV_PART_ITEMS);
    return keyboard;
}

static void keyboard_event(lv_event_t *e)
{
    lv_obj_t *kb = lv_event_get_user_data(e);
    lv_keyboard_set_textarea(kb, lv_event_get_target(e));
}
static void continuous_changed(lv_event_t *e)
{
    bool *continuous = lv_event_get_user_data(e);
    *continuous = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
}

static void continuous_checkbox(lv_obj_t *parent, bool *continuous)
{
    lv_obj_t *checkbox = lv_checkbox_create(parent);
    lv_checkbox_set_text(checkbox, "Keep moving on signals");
    lv_obj_set_style_text_font(checkbox, &lv_font_montserrat_16, 0);
    if (*continuous) lv_obj_add_state(checkbox, LV_STATE_CHECKED);
    lv_obj_add_event_cb(checkbox, continuous_changed, LV_EVENT_VALUE_CHANGED, continuous);
}

static void channel_details(unsigned index);

static void select_channel(lv_event_t *event)
{
    channel_details((unsigned)(uintptr_t)lv_event_get_user_data(event));
}

static void channels_menu(void)
{
    lv_obj_t *box = open_modal("Channel library", 435, 430);
    lv_obj_t *line = row(box, 46, 6);
    button(line, "Save current", CHANNEL_NEW, 141, 42);
    button(line, "Recall old preset", RECALL, 163, 42);
    line = row(box, 46, 6);
    button(line, "Scan all", CHANNEL_SCAN, 110, 42);
    button(line, "Scan favourites", CHANNEL_SCAN_FAV, 146, 42);
    continuous_checkbox(box, &scan_continuous);
    button(box, "SD import / export", CHANNEL_CSV, 165, 42);
    const unsigned count = receiver_channel_count();
    const unsigned pages = count ? (count + CHANNEL_PAGE_SIZE - 1) / CHANNEL_PAGE_SIZE : 1;
    if (channel_page >= pages) channel_page = pages - 1;
    if (!count) label(box, "No channels saved yet.", DIM);
    if (pages > 1) {
        line = row(box, 46, 6);
        if (channel_page) button(line, "Previous", CHANNEL_PREV, 107, 42);
        textf(label(line, "", DIM), "%u / %u", channel_page + 1, pages);
        if (channel_page + 1 < pages) button(line, "Next", CHANNEL_NEXT, 94, 42);
    }
    const unsigned first = channel_page * CHANNEL_PAGE_SIZE;
    for (unsigned i = first; i < count && i < first + CHANNEL_PAGE_SIZE; ++i) {
        receiver_channel_t channel;
        if (!receiver_channel_get(i, &channel)) continue;
        char title[96];
        snprintf(title, sizeof(title), "%s%s   %.6f MHz  %s",
                 channel.favourite ? "* " : "", channel.name, channel.frequency / 1e6,
                 channel.decoder ? digital_names[channel.decoder] : mode_names[channel.mode]);
        lv_obj_t *item = button(box, title, CLOSE, lv_pct(100), 42);
        lv_obj_t *caption = lv_obj_get_child(item, 0);
        lv_obj_set_width(caption, lv_pct(95));
        lv_label_set_long_mode(caption, LV_LABEL_LONG_DOT);
        lv_obj_remove_event_cb(item, do_action);
        lv_obj_add_event_cb(item, select_channel, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    }
    hint = label(box, "", WARN);
}

static void channel_details(unsigned index)
{
    if (!receiver_channel_get(index, &channel_draft)) return;
    channel_index = index;
    lv_obj_t *box = open_modal(channel_draft.name, 435, 306);
    lv_obj_t *description = label(box, "", TEXT);
    textf(description, "%.6f MHz   %s\nBW %lu Hz   Step %lu Hz\nGain %d   Squelch %d dBFS%s",
          channel_draft.frequency / 1e6,
          channel_draft.decoder ? digital_names[channel_draft.decoder] : mode_names[channel_draft.mode],
          (unsigned long)channel_draft.bandwidth, (unsigned long)channel_draft.step,
          channel_draft.gain, channel_draft.squelch, channel_draft.favourite ? "   Favourite" : "");
    lv_obj_set_width(description, lv_pct(100));
    lv_obj_t *line = row(box, 47, 7);
    button(line, "Tune", CHANNEL_TUNE, 90, 42);
    button(line, "Edit", CHANNEL_EDIT, 90, 42);
    button(line, "Delete", CHANNEL_DELETE, 90, 42);
    line = row(box, 47, 7);
    button(line, "Use current settings", CHANNEL_UPDATE, 171, 42);
    button(line, "Back to library", MEM, 151, 42);
    hint = label(box, "", WARN);
}

static void channel_editor(void)
{
    lv_obj_t *box = open_modal("Save channel", 435, 420);
    channel_name = lv_textarea_create(box);
    lv_obj_set_width(channel_name, lv_pct(100));
    lv_textarea_set_one_line(channel_name, true);
    lv_textarea_set_max_length(channel_name, KSDR_CHANNEL_NAME - 1);
    lv_textarea_set_text(channel_name, channel_draft.name);
    channel_favourite = channel_draft.favourite;
    lv_obj_t *check = lv_checkbox_create(box);
    lv_checkbox_set_text(check, "Favourite");
    if (channel_favourite) lv_obj_add_state(check, LV_STATE_CHECKED);
    lv_obj_add_event_cb(check, continuous_changed, LV_EVENT_VALUE_CHANGED, &channel_favourite);
    button(box, "Save", CHANNEL_STORE, 105, 42);
    hint = label(box, "", WARN);
    lv_obj_t *keyboard = create_keyboard(box, 148);
    lv_keyboard_set_textarea(keyboard, channel_name);
}

static void scanner_menu(void)
{
    lv_obj_t *box = open_modal("Auto scan", 439, 457);
    static const char *const titles[] = {"Start MHz", "Stop MHz", "Step kHz"};
    uint32_t values[] = {range_start, range_stop, range_step};
    lv_obj_t *line = row(box, 76, 6);
    for (unsigned i = 0; i < 3; ++i) {
        lv_obj_t *group = lv_obj_create(line);
        panel(group, BG);
        lv_obj_set_style_pad_all(group, 0, 0);
        lv_obj_set_size(group, 0, lv_pct(100));
        lv_obj_set_flex_grow(group, 1);
        label(group, titles[i], DIM);
        lv_obj_t *field = range_fields[i] = lv_textarea_create(group);
        lv_obj_set_size(field, lv_pct(100), 44);
        lv_obj_set_style_text_font(field, &lv_font_montserrat_16, 0);
        lv_obj_align(field, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_textarea_set_one_line(field, true);
        lv_textarea_set_max_length(field, 12);
        lv_textarea_set_accepted_chars(field, "0123456789.");
        char number[20];
        snprintf(number, sizeof(number), i == 2 ? "%.3f" : "%.6f", values[i] / (i == 2 ? 1e3 : 1e6));
        char *tail = number + strlen(number);
        while (tail > number && tail[-1] == '0') --tail;
        if (tail > number && tail[-1] == '.') --tail;
        *tail = 0;
        lv_textarea_set_text(field, number);
    }
    lv_obj_t *instructions = label(box, "Uses the current mode and squelch. With squelch off, scan uses -55 dBFS.", DIM);
    lv_obj_set_width(instructions, lv_pct(100));
    continuous_checkbox(box, &scan_continuous);
    line = row(box, 46, 8);
    button(line, "Start scan", SCAN_START, 128, 42);
    button(line, "Stop scan", SCAN_STOP, 108, 42);
    button(line, "Panorama", PANO_START, 112, 42);
    receiver_status_t status;
    receiver_get(NULL, &status);
    hint = label(box, scanning ? "Scan is active." : status.streaming && !status.simulation ?
                 "Ready to scan live signals." : "Connect the SDR to scan live signals.", WARN);
    lv_obj_set_width(hint, lv_pct(100));
    lv_obj_t *keyboard = create_keyboard(box, 142);
    lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_NUMBER);
    lv_keyboard_set_textarea(keyboard, range_fields[0]);
    for (unsigned i = 0; i < 3; ++i)
        lv_obj_add_event_cb(range_fields[i], keyboard_event, LV_EVENT_CLICKED, keyboard);
}

static uint32_t read_scan_field(lv_obj_t *field, double scale)
{
    const char *text = lv_textarea_get_text(field);
    char *end;
    double hz = strtod(text, &end) * scale;
    if (end == text || *end || !isfinite(hz) || hz < 1 || hz > KSDR_MAX_HZ) return 0;
    return (uint32_t)llround(hz);
}

static void panorama_tune(lv_event_t *event)
{
    lv_indev_t *input = lv_indev_active();
    if (!input) return;
    lv_point_t point;
    lv_indev_get_point(input, &point);
    lv_area_t area;
    lv_obj_get_content_coords(lv_event_get_target(event), &area);
    if (point.x < area.x1 || point.x > area.x2 || area.x2 <= area.x1) return;
    const unsigned column = (uint64_t)(point.x - area.x1) * (PANO_POINTS - 1) / (area.x2 - area.x1);
    if (pano_levels[column] == LV_CHART_POINT_NONE) return;
    const uint32_t hz = pano_start + (uint64_t)(pano_stop - pano_start) * column / (PANO_POINTS - 1);
    pano_previous = 0;
    if (receiver_tune(hz)) close_modal();
}

static bool panorama_next(void)
{
    const uint32_t span = pano_stop - pano_start;
    const uint32_t center = pano_start + (uint64_t)span * (2 * pano_index + 1) / (2 * pano_slices);
    if (!esp_rtl_sdr_normalize_frequency(center, &pano_frequency) || !receiver_tune(pano_frequency)) return false;
    pano_since = lv_tick_get();
    return true;
}

static void start_panorama(const receiver_settings_t *settings, const receiver_status_t *status)
{
    digital_status_t digital;
    lora_status_t lora;
    receiver_digital_status(&digital);
    receiver_lora_status(&lora);
    const uint32_t start = read_scan_field(range_fields[0], 1e6);
    const uint32_t stop = read_scan_field(range_fields[1], 1e6);
    if (!status->connected || !status->streaming || status->simulation ||
        digital.mode != DIGITAL_OFF || lora.mode != LORA_OFF || scanning || rtl_tcp_connected()) {
        lv_label_set_text(hint, "Stop digital monitoring and scanning before starting a panorama.");
        return;
    }
    if (start < KSDR_MIN_HZ || stop <= start || stop - start < ESP_RTL_SDR_FREQ_QUANT_HZ ||
        stop - start > settings->rate * 24u) {
        lv_label_set_text(hint, "Enter a span between one tuner step and 24 times the sample rate.");
        return;
    }
    lv_obj_t *box = open_modal("Swept panorama", 437, 385);
    pano_start = start;
    pano_stop = stop;
    pano_rate = settings->rate;
    pano_previous = settings->frequency;
    const uint32_t usable = pano_rate / 2;
    pano_slices = (stop - start + usable - 1) / usable;
    pano_index = 0;
    textf(label(box, "", DIM), "%.3f to %.3f MHz. Tap a measured signal to tune.", start / 1e6, stop / 1e6);
    pano_chart = lv_chart_create(box);
    lv_obj_set_size(pano_chart, lv_pct(100), 220);
    lv_chart_set_axis_range(pano_chart, LV_CHART_AXIS_PRIMARY_Y, -115, -10);
    lv_chart_set_point_count(pano_chart, PANO_POINTS);
    pano_series = lv_chart_add_series(pano_chart, lv_color_hex(ACCENT), LV_CHART_AXIS_PRIMARY_Y);
    for (unsigned i = 0; i < PANO_POINTS; ++i) pano_levels[i] = LV_CHART_POINT_NONE;
    lv_chart_set_ext_y_array(pano_chart, pano_series, pano_levels);
    lv_obj_add_flag(pano_chart, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(pano_chart, panorama_tune, LV_EVENT_CLICKED, NULL);
    pano_note = label(box, "Waiting for the first FFT slice", TEXT);
    if (!panorama_next()) {
        pano_index = pano_slices;
        lv_label_set_text(pano_note, "Tuner rejected the first slice");
    }
}

static void update_panorama(unsigned count, const receiver_settings_t *s, const receiver_status_t *status)
{
    if (!pano_chart || pano_index >= pano_slices) return;
    if (s->frequency != pano_frequency || s->rate != pano_rate || !status->connected || rtl_tcp_connected() ||
        lv_tick_elaps(pano_since) > 3000) {
        pano_index = pano_slices;
        lv_label_set_text(pano_note, "Sweep interrupted");
        return;
    }
    if (!count || status->applied_frequency != pano_frequency ||
        center_hz != pano_frequency || span_hz != pano_rate || lv_tick_elaps(pano_since) < 450) return;

    const uint32_t span = pano_stop - pano_start;
    const uint32_t left = pano_start + (uint64_t)span * pano_index / pano_slices;
    const uint32_t right = pano_start + (uint64_t)span * (pano_index + 1) / pano_slices;
    for (unsigned i = 0; i < PANO_POINTS; ++i) {
        const uint32_t hz = pano_start + (uint64_t)span * i / (PANO_POINTS - 1);
        if (hz < left || hz > right) continue;
        const int64_t offset = (int64_t)hz - center_hz + span_hz / 2;
        const int64_t half_column = span / (2 * (PANO_POINTS - 1));
        const unsigned first = offset > half_column ? (offset - half_column) * count / span_hz : 0;
        const unsigned last = (offset + half_column) * count / span_hz;
        float peak = -115;
        for (unsigned j = first; j <= last && j < count; ++j) peak = fmaxf(peak, bins[j]);
        if (first < count) pano_levels[i] = (int32_t)fminf(-10, peak);
    }
    lv_chart_refresh(pano_chart);
    if (++pano_index == pano_slices) {
        receiver_tune(pano_previous);
        pano_previous = 0;
        unsigned peak = 0;
        int32_t power = INT32_MIN;
        for (unsigned i = 0; i < PANO_POINTS; ++i) {
            if (pano_levels[i] != LV_CHART_POINT_NONE && pano_levels[i] > power) {
                power = pano_levels[i];
                peak = i;
            }
        }
        const uint32_t hz = pano_start + (uint64_t)(pano_stop - pano_start) * peak / (PANO_POINTS - 1);
        if (power == INT32_MIN) lv_label_set_text(pano_note, "No FFT data captured");
        else textf(pano_note, "Peak %.6f MHz   %ld dBFS", hz / 1e6, (long)power);
    } else if (!panorama_next()) {
        pano_index = pano_slices;
        lv_label_set_text(pano_note, "Tuner rejected the next slice");
    } else textf(pano_note, "Sweeping slice %u of %u", pano_index + 1, pano_slices);
}

static bool scan_tune(uint32_t channel)
{
    if (!esp_rtl_sdr_normalize_frequency(channel, &scan_tuned) || !receiver_tune(channel)) return false;
    scan_channel = channel;
    scan_since = lv_tick_get();
    scan_holding = false;
    return true;
}

static bool next_saved_channel(unsigned start)
{
    const unsigned count = receiver_channel_count();
    for (unsigned i = 0; i < count; ++i) {
        const unsigned index = (start + i) % count;
        receiver_channel_t channel;
        if (!receiver_channel_get(index, &channel) || (scan_favourites && !channel.favourite)) continue;
        if (!esp_rtl_sdr_normalize_frequency(channel.frequency, &scan_tuned) ||
            !receiver_channel_apply(&channel)) continue;
        scan_index = index;
        scan_since = lv_tick_get();
        scan_holding = false;
        return true;
    }
    return false;
}

static void start_scan(const receiver_status_t *status)
{
    if (status->simulation) {
        lv_label_set_text(hint, "Turn off Simulation in Settings to scan live signals.");
        return;
    }
    if (!status->connected) {
        lv_label_set_text(hint, "Connect the SDR dongle to the USB host port.");
        return;
    }
    if (!status->streaming) {
        textf(hint, "Waiting for live I/Q. %s", status->message);
        return;
    }
    uint32_t start = read_scan_field(range_fields[0], 1e6);
    uint32_t stop = read_scan_field(range_fields[1], 1e6);
    uint32_t step = read_scan_field(range_fields[2], 1e3);
    if (start < KSDR_MIN_HZ || stop <= start || step < ESP_RTL_SDR_FREQ_QUANT_HZ || step > stop - start) {
        lv_label_set_text(hint, "Enter a valid range and a step within that range.");
        return;
    }
    if (!scan_tune(start)) {
        lv_label_set_text(hint, "The tuner rejected this frequency.");
        return;
    }
    // Auto Scan and LoRa monitoring are mutually exclusive.
    lora_status_t lora;
    receiver_lora_status(&lora);
    if (lora.mode != LORA_OFF) receiver_lora_stop();
    scan_saved = false;
    range_start = start;
    range_stop = stop;
    range_step = step;
    scanning = true;
    scan_message = NULL;
    close_modal();
}

static void scan_update(const receiver_settings_t *settings, const receiver_status_t *status,
                        const lora_status_t *lora)
{
    if (!scanning) return;
    if (rtl_tcp_connected()) { scanning = scan_holding = false; return; }
    if (settings->frequency != scan_tuned || status->simulation ||
        !status->connected || lora->mode != LORA_OFF) {
        scanning = scan_holding = false;
        scan_message = "Scan stopped";
        return;
    }
    if (!status->streaming || status->applied_frequency != scan_tuned) {
        if (lv_tick_elaps(scan_since) >= 3000) {
            scanning = scan_holding = false;
            scan_message = "Scan stopped: tuner timeout";
        }
        return;
    }
    // Allow for tuner settling and the receiver's 200 ms signal-report interval.
    if (lv_tick_elaps(scan_since) < 500) return;
    int threshold = settings->squelch == -100 ? -55 : settings->squelch;
    if (!scan_continuous && status->signal_db >= threshold) {
        scan_holding = true;
        scan_last_signal = lv_tick_get();
        return;
    }
    if (!scan_continuous && scan_holding && lv_tick_elaps(scan_last_signal) < 1500) return;
    const uint32_t next = range_stop >= scan_channel && range_stop - scan_channel >= range_step ?
                          scan_channel + range_step : range_start;
    if (!(scan_saved ? next_saved_channel(scan_index + 1) : scan_tune(next))) {
        scanning = scan_holding = false;
        scan_message = "Scan stopped: tune failed";
    }
}

static void join_menu(const char *ssid)
{
    lv_obj_t *box = open_modal("Join your Wi-Fi", 437, 446);
    join_from_scan = ssid != NULL;
    net_ssid = lv_textarea_create(box);
    net_psk = lv_textarea_create(box);
    lv_textarea_set_one_line(net_ssid, true);
    lv_textarea_set_one_line(net_psk, true);
    lv_textarea_set_placeholder_text(net_ssid, "Network name (SSID)");
    lv_textarea_set_placeholder_text(net_psk, "Wi-Fi password");
    lv_textarea_set_max_length(net_ssid, 32);
    lv_textarea_set_max_length(net_psk, 64);
    lv_textarea_set_password_mode(net_psk, true);
    if (ssid) {
        lv_textarea_set_text(net_ssid, ssid);
        lv_obj_add_state(net_ssid, LV_STATE_DISABLED);
    }
    lv_obj_set_width(net_ssid, lv_pct(100));
    lv_obj_set_width(net_psk, lv_pct(100));
    button(box, "Connect", JOIN, 131, 40);
    hint = label(box, "", WARN);
    lv_obj_t *kb = create_keyboard(box, 168);
    lv_keyboard_set_textarea(kb, ssid ? net_psk : net_ssid);
    lv_obj_add_event_cb(net_ssid, keyboard_event, LV_EVENT_CLICKED, kb);
    lv_obj_add_event_cb(net_psk, keyboard_event, LV_EVENT_CLICKED, kb);
}
static void select_access_point(lv_event_t *e)
{
    unsigned idx = (unsigned)(uintptr_t)lv_event_get_user_data(e);
    if (idx >= ui_scan.count) return;
    const portal_access_point_t *point = &ui_scan.points[idx];
    if (point->security == PORTAL_WIFI_UNSUPPORTED) return;
    if ((point->saved && portal_rejoin(point->ssid)) ||
        (point->security == PORTAL_WIFI_OPEN && portal_join(point->ssid, "", false))) {
        network_menu();
    } else {
        join_menu(point->ssid);
    }
}

static void render_scan(void)
{
    portal_scan_result(&ui_scan);
    if (shown_scan == ui_scan.generation) return;
    shown_scan = ui_scan.generation;
    lv_obj_clean(scan_list);
    if (ui_scan.state != WIFI_SCAN_READY || !ui_scan.count) {
        const char *status = ui_scan.state == WIFI_SCAN_BUSY ? "Scanning nearby networks..." :
            ui_scan.state == WIFI_SCAN_ERROR ? (ui_scan.error[0] ? ui_scan.error : "Wi-Fi scan unavailable.") :
            "No networks found. Try again or enter the SSID.";
        lv_obj_set_width(label(scan_list, status, DIM), lv_pct(100));
        return;
    }
    for (unsigned i = 0; i < ui_scan.count; i++) {
        const portal_access_point_t *point = &ui_scan.points[i];
        char text[86];
        const char *tag = point->security == PORTAL_WIFI_UNSUPPORTED ? "Unsupported" :
                          point->saved ? "Saved" : point->security == PORTAL_WIFI_OPEN ? "Open" : "Secured";
        snprintf(text, sizeof(text), "%.32s   |   %d dBm   |   %s", point->ssid, point->rssi, tag);
        lv_obj_t *b = button(scan_list, text, CLOSE, lv_pct(100), 43);
        lv_obj_t *caption = lv_obj_get_child(b, 0);
        lv_obj_set_width(caption, lv_pct(95));
        lv_label_set_long_mode(caption, LV_LABEL_LONG_DOT);
        lv_obj_remove_event_cb(b, do_action);
        lv_obj_add_event_cb(b, select_access_point, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        if (point->security == PORTAL_WIFI_UNSUPPORTED) lv_obj_add_state(b, LV_STATE_DISABLED);
    }
}

static void scan_menu(void)
{
    lv_obj_t *box = open_modal("Nearby Wi-Fi networks", 436, 412);
    lv_obj_t *line = row(box, 48, 8);
    button(line, "Scan again", WIFI_RESCAN, 127, 43);
    button(line, "Enter SSID", JOIN, 123, 43);
    scan_list = lv_obj_create(box);
    panel(scan_list, BG);
    lv_obj_set_size(scan_list, lv_pct(100), 272);
    lv_obj_add_flag(scan_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(scan_list, 3, 0);
    lv_obj_set_style_pad_row(scan_list, 5, 0);
    lv_obj_set_flex_flow(scan_list, LV_FLEX_FLOW_COLUMN);
    shown_scan = UINT32_MAX;
    if (!portal_scan()) {
        lv_obj_set_width(label(scan_list, "Wi-Fi scan unavailable.", WARN), lv_pct(100));
        scan_list = NULL;
    } else render_scan();
}

static char saved_ssids[KSDR_WIFI_PROFILES_MAX][33];

static void select_saved(lv_event_t *e)
{
    unsigned idx = (unsigned)(uintptr_t)lv_event_get_user_data(e);
    if (portal_rejoin(saved_ssids[idx])) network_menu();
    else if (hint) lv_label_set_text(hint, "Profile is unavailable.");
}

static void saved_menu(void)
{
    lv_obj_t *box = open_modal("Saved Wi-Fi networks", 436, 414);
    unsigned count = portal_saved(saved_ssids);
    if (!count) label(box, "Connect to a network to save its profile.", DIM);
    else {
        lv_obj_t *line = row(box, 48, 8);
        button(line, "Forget all", FORGET, 113, 43);
        button(line, "Scan networks", WIFI_SCAN, 147, 43);
        for (unsigned i = 0; i < count; i++) {
            lv_obj_t *b = button(box, saved_ssids[i], CLOSE, lv_pct(100), 43);
            lv_obj_remove_event_cb(b, do_action);
            lv_obj_add_event_cb(b, select_saved, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        }
        hint = label(box, "", WARN);
    }
}

static void play_recording(lv_event_t *event)
{
    unsigned index = (uintptr_t)lv_event_get_user_data(event);
    if (index >= REC_FILES_MAX || !recorder_play(recording_names[index])) {
        lv_label_set_text(hint, "SD task busy");
        return;
    }
    scanning = scan_holding = false;
    receiver_lora_stop();
    lv_label_set_text(hint, "Opening recording...");
}

static void render_recordings(void)
{
    uint32_t before = recordings_revision;
    const unsigned count = recorder_list(recording_names, REC_FILES_MAX, &recordings_revision);
    if (before == recordings_revision) return;
    lv_obj_clean(recordings_list);
    for (unsigned i = 0; i < count; ++i) {
        lv_obj_t *item = button(recordings_list, recording_names[i], CLOSE, lv_pct(100), 42);
        lv_obj_remove_event_cb(item, do_action);
        lv_obj_add_event_cb(item, play_recording, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    }
}

static void recordings_menu(void)
{
    lv_obj_t *box = open_modal("SD recordings", 435, 422);
    lv_obj_t *line = row(box, 47, 6);
    button(line, "Refresh", REC_REFRESH, 111, 42);
    button(line, "Stop playback", REC_STOP, 149, 42);
    button(line, "Record", RECORD, 103, 42);
    rec_note = label(box, "", TEXT);
    lv_obj_set_width(rec_note, lv_pct(100));
    hint = label(box, "", WARN);
    recordings_list = lv_obj_create(box);
    panel(recordings_list, BG);
    lv_obj_set_size(recordings_list, lv_pct(100), 207);
    lv_obj_set_flex_flow(recordings_list, LV_FLEX_FLOW_COLUMN);
    recordings_revision = UINT32_MAX;
    render_recordings();
    if (!recorder_list_request()) lv_label_set_text(hint, "SD task busy. Refresh when it finishes.");
}

static void record_menu(void)
{
    lv_obj_t *box = open_modal("Record to SD card", 430, 325);
    rec_note = label(box, "", ACCENT);
    lv_obj_set_width(rec_note, lv_pct(100));
    label(box, "Files go in /sdcard/KSDR.", DIM);
    lv_obj_t *line = row(box, 50, 7);
    button(line, "Audio WAV", REC_AUDIO, 117, 44);
    button(line, "Raw I/Q", REC_RAW, 111, 44);
    button(line, "Stop", REC_STOP, 83, 44);
    line = row(box, 50, 7);
    button(line, "30 s I/Q clip", REC_CLIP, 144, 44);
    button(line, "Browse / play", REC_BROWSE, 145, 44);
    lv_obj_t *note = label(box, "WAV is mono 48 kHz. Raw I/Q is interleaved CU8. Stop recording before removing the card.", DIM);
    lv_obj_set_width(note, lv_pct(100));
    hint = label(box, "", WARN);
}

static void digital_decode_click(lv_event_t *e)
{
    digital_mode_t mode = (digital_mode_t)(uintptr_t)lv_event_get_user_data(e);
    if (!receiver_digital_start(mode)) lv_label_set_text(hint, "Start live RF or simulation first.");
    else lv_label_set_text(hint, mode == DIGITAL_APRS ? "APRS: open squelch for packet reception." :
                          digital_voice_available(mode) ? "Audio requires a valid unencrypted voice burst." :
                          "Metadata only. This build has no voice codec.");
}

static void dmr_slot_changed(lv_event_t *e)
{
    digital_dmr_select_slot((dmr_slot_t)lv_dropdown_get_selected(lv_event_get_target(e)));
}

static void digital_menu(void)
{
    lv_obj_t *box = open_modal("Digital radio", 449, 431);
    lv_obj_t *line = row(box, 47, 6);
    button(line, "LoRa channels", LORA_MENU, 151, 42);
    button(line, "Stop decoder", DIGITAL_STOP_ACTION, 144, 42);
    for (unsigned i = DIGITAL_APRS; i < DIGITAL_COUNT;) {
        line = row(box, 47, 5);
        unsigned end = i + 3 < DIGITAL_COUNT ? i + 3 : DIGITAL_COUNT;
        for (; i < end; i++) {
            lv_obj_t *b = button(line, digital_names[i], CLOSE, 129, 43);
            lv_obj_remove_event_cb(b, do_action);
            lv_obj_add_event_cb(b, digital_decode_click, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        }
    }
    line = row(box, 45, 10);
    label(line, "DMR audio slot", DIM);
    lv_obj_t *dmr_slot_picker = lv_dropdown_create(line);
    lv_obj_set_width(dmr_slot_picker, 150);
    lv_dropdown_set_options(dmr_slot_picker, "Auto\nSlot 1\nSlot 2");
    lv_dropdown_set_selected(dmr_slot_picker, digital_dmr_slot());
    lv_obj_add_event_cb(dmr_slot_picker, dmr_slot_changed, LV_EVENT_VALUE_CHANGED, NULL);
    digital_note = label(box, "", ACCENT);
    lv_obj_set_width(digital_note, lv_pct(100));
    digital_data = label(box, "", TEXT);
    lv_obj_set_width(digital_data, lv_pct(100));
    hint = label(box, "Tune to a channel before choosing a decoder.", DIM);
    lv_obj_set_width(hint, lv_pct(100));
}

static void lora_menu(void)
{
    lv_obj_t *box = open_modal("LoRa channel monitor", 439, 402);
    lora_note = label(box, "", ACCENT);
    lv_obj_set_width(lora_note, lv_pct(100));
    lv_obj_t *line = row(box, 48, 7);
    lora_bw = lv_dropdown_create(line);
    lv_obj_set_width(lora_bw, 115);
    lv_dropdown_set_options(lora_bw, "125 kHz\n250 kHz\n500 kHz");
    lv_dropdown_set_selected(lora_bw, lora_bandwidth_index);
    lora_sf = lv_dropdown_create(line);
    lv_obj_set_width(lora_sf, 87);
    lv_dropdown_set_options(lora_sf, "SF7\nSF8\nSF9\nSF10\nSF11\nSF12");
    lv_dropdown_set_selected(lora_sf, lora_spread_index);
    lora_polarity = lv_dropdown_create(line);
    lv_obj_set_width(lora_polarity, 123);
    lv_dropdown_set_options(lora_polarity, "Normal IQ\nInverted IQ");
    lv_dropdown_set_selected(lora_polarity, lora_inverted);
    continuous_checkbox(box, &lora_continuous);
    line = row(box, 49, 7);
    button(line, "Monitor", LORA_MONITOR_ACTION, 111, 44);
    button(line, "Scan 8 channels", LORA_SWEEP_ACTION, 151, 44);
    button(line, "Stop", LORA_STOP_ACTION, 77, 44);
    lv_obj_t *guide = label(box, "Start at the current dial frequency. Each scan step is one bandwidth higher. Audio pauses while monitoring.", DIM);
    lv_obj_set_width(guide, lv_pct(100));
    line = row(box, 45, 7);
    button(line, "LoRaWAN keys", LORA_KEYS, 152, 41);
    lora_payload = label(box, "", TEXT);
    lv_obj_set_width(lora_payload, lv_pct(100));
    hint = label(box, "", WARN);
    lv_obj_set_width(hint, lv_pct(100));
}

static void lora_key_menu(void)
{
    lv_obj_t *box = open_modal("LoRaWAN 1.0.x session", 444, 457);
    lv_obj_t *notice = label(box, "Use the session keys for your device. Keys are kept in RAM until restart or cleared.", DIM);
    lv_obj_set_width(notice, lv_pct(100));
    lv_obj_t **fields[] = {&lora_app_key, &lora_network_key, &lora_counter};
    const char *const names[] = {"AppSKey (32 hex digits)", "NwkSKey (32 hex digits)", "FCnt upper 16 bits (hex, default 0)"};
    for (unsigned i = 0; i < 3; i++) {
        *fields[i] = lv_textarea_create(box);
        lv_textarea_set_one_line(*fields[i], true);
        lv_textarea_set_accepted_chars(*fields[i], "0123456789abcdefABCDEF");
        lv_textarea_set_placeholder_text(*fields[i], names[i]);
        lv_textarea_set_max_length(*fields[i], i < 2 ? 32 : 4);
        lv_textarea_set_password_mode(*fields[i], i < 2);
        lv_obj_set_height(*fields[i], 36);
        lv_obj_set_width(*fields[i], lv_pct(100));
    }
    lv_obj_t *line = row(box, 43, 7);
    button(line, "Load session", LORA_KEYS_SAVE, 138, 40);
    button(line, "Clear session", LORA_KEYS_CLEAR, 138, 40);
    hint = label(box, "", WARN);
    lv_obj_t *keyboard = create_keyboard(box, 141);
    lv_keyboard_set_textarea(keyboard, lora_app_key);
    for (unsigned i = 0; i < 3; i++)
        lv_obj_add_event_cb(*fields[i], keyboard_event, LV_EVENT_CLICKED, keyboard);
}

static void do_action(lv_event_t *event)
{
    action_t action = (action_t)(intptr_t)lv_event_get_user_data(event);
    receiver_settings_t s;
    receiver_status_t d;
    receiver_get(&s, &d);
    switch (action) {
        case CLOSE: close_modal(); break;
        case KEYPAD: keypad(); break;
        case MODE: mode_menu(); break;
        case FM_EXACT:
            if (!fm_grid_suggestion(s.frequency) || scanning || d.replay || rtl_tcp_connected() || recorder_busy()) break;
            s.mode = WFM;
            s.bandwidth = mode_bw[WFM];
            s.step = 100000;
            s.squelch = -100;
            receiver_select_analog(&s);
            break;
        case FM_PRESET:
            if (!fm_preview || fm_preview != fm_grid_suggestion(s.frequency) ||
                scanning || d.replay || rtl_tcp_connected() || recorder_busy()) {
                mode_menu();
                break;
            }
            s.frequency = fm_preview;
            s.mode = WFM;
            s.bandwidth = mode_bw[WFM];
            s.step = 100000;
            s.squelch = -100;
            if (receiver_select_analog(&s)) close_modal();
            break;
        case BAND: band_menu(); break;
        case TOOLS: tools(); break;
        case RSP_ROUTE:
            if (d.rsp1 && !recorder_busy() && !rtl_tcp_connected())
                receiver_rsp_select(!receiver_rsp_legacy());
            close_modal();
            break;
        case DIAG: {
            lv_obj_t *box = open_modal("Receiver diagnostics", 450, 400);
            lv_obj_t *line = row(box,46,6);
            button(line, "Retry USB", RETRY, 112, 42);
            if (d.rsp1) {
                if (!recorder_busy() && !rtl_tcp_connected())
                    button(line, receiver_rsp_legacy() ? "RF B  >  Switch to A" : "RF A  >  Switch to B", RSP_ROUTE, 218, 42);
                else label(box,"Stop SD and RTL-TCP to switch RF.", WARN);
            }
            diagnostic = label(box, "", TEXT);
            lv_obj_set_width(diagnostic, lv_pct(100));
            break;
        }
        case DOWN: receiver_tune((int64_t)s.frequency - s.step); break;
        case UP: receiver_tune((int64_t)s.frequency + s.step); break;
        case MEM: channels_menu(); break;
        case CHANNEL_PREV:
            if (channel_page) --channel_page;
            channels_menu();
            break;
        case CHANNEL_NEXT:
            ++channel_page;
            channels_menu();
            break;
        case CHANNEL_CSV: {
            lv_obj_t *box = open_modal("Channel CSV", 435, 270);
            lv_obj_t *line = row(box, 48, 8);
            button(line, "Import", CHANNEL_IMPORT, 105, 42);
            button(line, "Export", CHANNEL_EXPORT, 105, 42);
            button(line, "Library", MEM, 105, 42);
            label(box, "Import from /KSDR/channels.csv", DIM);
            rec_note = label(box, "", TEXT);
            lv_obj_set_width(rec_note, lv_pct(100));
            break;
        }
        case CHANNEL_IMPORT:
        case CHANNEL_EXPORT:
            scanning = scan_holding = false;
            if (!recorder_channels_csv(action == CHANNEL_IMPORT)) lv_label_set_text(rec_note, "SD task busy");
            break;
        case CHANNEL_NEW: {
            digital_status_t digital;
            receiver_digital_status(&digital);
            channel_index = receiver_channel_count();
            if (channel_index >= KSDR_CHANNEL_MAX) {
                lv_label_set_text(hint, "Channel library is full");
                break;
            }
            channel_draft = (receiver_channel_t){
                .frequency = s.frequency, .bandwidth = s.bandwidth, .step = s.step,
                .gain = s.gain, .squelch = s.squelch, .mode = s.mode, .decoder = digital.mode,
                .slot = digital_dmr_slot(),
            };
            snprintf(channel_draft.name, sizeof(channel_draft.name), "%.6f MHz", s.frequency / 1e6);
            channel_editor();
            break;
        }
        case CHANNEL_EDIT: channel_editor(); break;
        case CHANNEL_UPDATE: {
            digital_status_t digital;
            receiver_digital_status(&digital);
            channel_draft.frequency = s.frequency;
            channel_draft.bandwidth = s.bandwidth;
            channel_draft.step = s.step;
            channel_draft.gain = s.gain;
            channel_draft.squelch = s.squelch;
            channel_draft.mode = s.mode;
            channel_draft.decoder = digital.mode;
            channel_draft.slot = digital_dmr_slot();
            channel_editor();
            break;
        }
        case CHANNEL_STORE:
            snprintf(channel_draft.name, sizeof(channel_draft.name), "%s", lv_textarea_get_text(channel_name));
            channel_draft.favourite = channel_favourite;
            if (receiver_channel_write(channel_index, &channel_draft)) {
                channel_page = channel_index / CHANNEL_PAGE_SIZE;
                channels_menu();
            } else lv_label_set_text(hint, "Enter a name and check storage");
            break;
        case CHANNEL_TUNE:
            scanning = scan_holding = false;
            if (receiver_channel_apply(&channel_draft)) close_modal();
            else lv_label_set_text(hint, "Unable to tune saved channel");
            break;
        case CHANNEL_DELETE: {
            lv_obj_t *box = open_modal("Delete saved channel?", 380, 215);
            label(box, channel_draft.name, TEXT);
            button(box, "Delete channel", CHANNEL_DELETE_CONFIRM, 155, 42);
            button(box, "Cancel", MEM, 95, 42);
            hint = label(box, "", WARN);
            break;
        }
        case CHANNEL_DELETE_CONFIRM:
            scanning = scan_holding = false;
            if (receiver_channel_delete(channel_index)) channels_menu();
            else lv_label_set_text(hint, "Could not delete channel");
            break;
        case CHANNEL_SCAN:
        case CHANNEL_SCAN_FAV:
            if (!d.streaming || !d.connected || d.simulation) {
                lv_label_set_text(hint, "Start live reception before scanning");
                break;
            }
            scan_favourites = action == CHANNEL_SCAN_FAV;
            if (!next_saved_channel(0)) {
                lv_label_set_text(hint, "No eligible saved channels");
                break;
            }
            scanning = scan_saved = true;
            scan_message = NULL;
            close_modal();
            break;
        case RECALL:
            if (receiver_recall_memory()) close_modal();
            else lv_label_set_text(hint, "No saved preset");
            break;
        case MUTE:
            if (s.volume) {
                prior_volume = s.volume;
                s.volume = 0;
            } else s.volume = prior_volume;
            receiver_set(&s);
            break;
        case ZOOM: zoom = zoom == 8 ? 1 : zoom * 2; restore_plot(); break;
        case SIM: receiver_simulate(!d.simulation); restore_plot(); close_modal(); break;
        case RETRY: receiver_retry(); close_modal(); break;
        case ROTATE: {
            lv_obj_t *box = open_modal("Display orientation", 398, 234);
            bool portrait = lv_display_get_horizontal_resolution(NULL) < lv_display_get_vertical_resolution(NULL);
            label(box, portrait ? "Current: Portrait" : "Current: Landscape", ACCENT);
            label(box, "Choose an orientation to restart.", DIM);
            lv_obj_t *r = row(box, 53, 8);
            button(r, "Portrait", PORTRAIT, 138, 45);
            button(r, "Landscape", LANDSCAPE, 151, 45);
            hint = label(box, "", WARN);
            break;
        }
        case PORTRAIT:
        case LANDSCAPE: {
            next_orientation = action == PORTRAIT;
            lv_obj_t *box = open_modal("Apply orientation", 385, 205);
            label(box, next_orientation ? "Restart in portrait?" : "Restart in landscape?", TEXT);
            button(box, "Save and restart", REBOOT, 183, 44);
            hint = label(box, "", WARN);
            break;
        }
        case REBOOT: {
            nvs_handle_t handle;
            esp_err_t err = nvs_open("ksdr", NVS_READWRITE, &handle);
            if (err == ESP_OK) {
                err = nvs_set_u8(handle, "portrait", next_orientation);
                if (err == ESP_OK) err = nvs_commit(handle);
                nvs_close(handle);
            }
            if (err == ESP_OK) esp_restart();
            else lv_label_set_text(hint, "Could not save orientation");
            break;
        }
        case EXIT_LAUNCHER: {
            scanning = scan_holding = false;
            lv_obj_t *box = open_modal("BSVV Launcher", 390, 192);
            hint = label(box, "Finishing SD work and saving settings...", ACCENT);
            recorder_stop();
            recorder_replay_stop();
            returning_to_launcher = true;
            break;
        }
        case ABOUT: about_menu(); break;
        case DIGITAL_MENU: digital_menu(); break;
        case DIGITAL_STOP_ACTION:
            receiver_digital_stop();
            lv_label_set_text(hint, "");
            break;
        case LORA_MENU: lora_menu(); break;
        case LORA_KEYS: lora_key_menu(); break;
        case LORA_KEYS_CLEAR:
            receiver_lora_clear_keys();
            lora_menu();
            break;
        case LORA_KEYS_SAVE:
            if (receiver_lora_keys(lv_textarea_get_text(lora_app_key), lv_textarea_get_text(lora_network_key),
                                   lv_textarea_get_text(lora_counter))) {
                lv_textarea_set_text(lora_app_key, "");
                lv_textarea_set_text(lora_network_key, "");
                lora_menu();
            } else lv_label_set_text(hint, "Enter both 32-digit hex keys.");
            break;
        case LORA_MONITOR_ACTION:
        case LORA_SWEEP_ACTION:
            lora_bandwidth_index = lv_dropdown_get_selected(lora_bw);
            lora_spread_index = lv_dropdown_get_selected(lora_sf);
            lora_inverted = lv_dropdown_get_selected(lora_polarity) != 0;
            if (s.rate < (125000u << lora_bandwidth_index)) {
                lv_label_set_text(hint, "Choose a sample rate at least as high as the LoRa bandwidth.");
                break;
            }
            if (receiver_lora_start(action == LORA_SWEEP_ACTION ? LORA_SWEEP : LORA_MONITOR,
                                    125000u << lora_bandwidth_index, LORA_MIN_SF + lora_spread_index, lora_inverted, lora_continuous))
                lv_label_set_text(hint, "");
            else lv_label_set_text(hint, "Live RF or simulation required. Check the start frequency.");
            break;
        case LORA_STOP_ACTION:
            receiver_lora_stop();
            lv_label_set_text(hint, "");
            break;
        case NETWORK: network_menu(); break;
        case PORTAL_ON: portal_enable(true); break;
        case PORTAL_OFF: portal_enable(false); break;
        case WEB_TUNE_ON: portal_allow_tuning(true); break;
        case WEB_TUNE_OFF: portal_allow_tuning(false); break;
        case WIFI_OFF: portal_wifi_off(); break;
        case WIFI_SCAN: scan_menu(); break;
        case WIFI_RESCAN: portal_scan(); break;
        case WIFI_SAVED: saved_menu(); break;
        case JOIN:
            if (!net_ssid) join_menu(NULL);
            else if ((!join_from_scan || lv_textarea_get_text(net_psk)[0]) &&
                     portal_join(lv_textarea_get_text(net_ssid), lv_textarea_get_text(net_psk), !join_from_scan))
                network_menu();
            else lv_label_set_text(hint, "Enter an SSID and a valid Wi-Fi password.");
            break;
        case FORGET: {
            lv_obj_t *box = open_modal("Forget saved networks?", 410, 197);
            label(box, "KSDR will clear all saved Wi-Fi profiles.", DIM);
            button(box, "Forget all networks", FORGET_CONFIRM, 191, 45);
            break;
        }
        case FORGET_CONFIRM:
            if (portal_forget_all()) network_menu();
            break;
        case TCP_MENU: {
            lv_obj_t *box = open_modal("RTL-TCP  |  LAN port 1234", 430, 282);
            lv_obj_t *note = label(box, "One client on this Wi-Fi subnet can change the tuner. An active session pauses local audio and spectrum. RTL-TCP has no login or encryption.", TEXT);
            lv_obj_set_width(note, lv_pct(100));
            lv_obj_t *line = row(box, 48, 8);
            button(line, "Enable RTL-TCP", TCP_ON, 157, 42);
            button(line, "Disable / reclaim", TCP_OFF, 169, 42);
            hint = label(box, rtl_tcp_connected() ? "Client active" : rtl_tcp_enabled() ? "Enabled" : "Disabled", ACCENT);
            break;
        }
        case TCP_ON:
            scanning = scan_holding = false;
            lv_label_set_text(hint, rtl_tcp_enable(true) ? "Enabled on Wi-Fi port 1234" : "Not enough memory to start");
            break;
        case TCP_OFF:
            rtl_tcp_enable(false);
            lv_label_set_text(hint, "Disabled. Local reception resumes.");
            break;
        case RECORD: record_menu(); break;
        case REC_BROWSE: recordings_menu(); break;
        case REC_REFRESH:
            lv_label_set_text(hint, recorder_list_request() ? "" : "SD task busy");
            break;
        case SCREEN_OFF: toggle_display(); break;
        case STOP_RX:
            scanning = scan_holding = false;
            scan_message = NULL;
            receiver_set_paused(true);
            close_modal();
            break;
        case SCANNER: {
            lora_status_t lora;
            receiver_lora_status(&lora);
            if (d.paused) receiver_set_paused(false);
            else if (scanning || lora.mode == LORA_SWEEP) {
                scanning = scan_holding = false;
                scan_message = "Scan stopped";
                if (lora.mode == LORA_SWEEP) receiver_lora_stop();
            } else scanner_menu();
            break;
        }
        case SCAN_START: start_scan(&d); break;
        case PANO_START: start_panorama(&s, &d); break;
        case SCAN_STOP: scanning = scan_holding = false; scan_message = "Scan stopped"; close_modal(); break;
        case REC_AUDIO:
        case REC_RAW:
        case REC_CLIP:
            if (rtl_tcp_connected()) lv_label_set_text(hint, "Reclaim local reception before recording.");
            else if (!d.streaming && !d.simulation) lv_label_set_text(hint, "Start reception before recording.");
            else if (!(action == REC_CLIP ? recorder_clip(s.frequency, s.rate) :
                       recorder_start(action == REC_AUDIO ? REC_WAV : REC_IQ, s.frequency, s.rate)))
                lv_label_set_text(hint, "Recorder busy or unavailable.");
            else lv_label_set_text(hint, "");
            break;
        case REC_STOP:
            recorder_stop();
            recorder_replay_stop();
            lv_label_set_text(hint, "Stopping SD activity...");
            break;
        case FILTER: {
            static const unsigned widths[MODE_COUNT][4] = {
                {120000, 150000, 180000, 200000}, {6250, 12500, 20000, 25000},
                {4500, 6000, 9000, 12000}, {1800, 2400, 2700, 3400},
                {1800, 2400, 2700, 3400}, {250, 500, 750, 1000},
                {3000, 4500, 6000, 8000},
            };
            const unsigned *choices = widths[s.mode];
            unsigned i = 0;
            while (i < 4 && choices[i] <= s.bandwidth) i++;
            s.bandwidth = choices[i % 4];
            receiver_set(&s);
            break;
        }
        case PALETTE: palette = (palette + 1) % 6; restore_plot(); close_modal(); break;
        case PEAK: peak_hold = !peak_hold; restore_plot(); close_modal(); break;
        case AVERAGE: averaging = !averaging; restore_plot(); close_modal(); break;
        case LAYOUT:
            layout = (layout + 1) % 4;
            spec_h = layout == 1 ? plot_h : layout == 2 ? 0 : 3 * plot_h / 5;
            waterfall_h = plot_h - spec_h;
            if (layout == 3) lv_obj_add_flag(plot, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(plot, LV_OBJ_FLAG_HIDDEN);
            restore_plot();
            close_modal();
            break;
    }
}

static void slider_changed(lv_event_t *e)
{
    receiver_settings_t s;
    receiver_get(&s, NULL);
    int value = lv_slider_get_value(lv_event_get_target(e));
    switch ((intptr_t)lv_event_get_user_data(e)) {
        case 0: s.volume = value; break;
        case 1: s.squelch = value; break;
        case 2: s.gain = value == 0 ? KSDR_GAIN_AUTO : (value - 1) * 10; break;
        default: return;
    }
    receiver_set(&s);
}

static uint16_t color565(unsigned rgb)
{
    return ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x07e0) | ((rgb >> 3) & 0x1f);
}

static uint16_t heat(float value)
{
    static const unsigned stops[6][5] = {
        {0x070e1a,0x142675,0x1559c2,0x30cafa,0xe7fbff},
        {0x080e18,0x163b78,0x8444a1,0xff7a45,0xfff1a4},
        {0x120915,0x6a125e,0xa42a31,0xff963b,0xffffcf},
        {0x140d30,0x255bf0,0x26c177,0xffce3a,0xfc385e},
        {0x080808,0x414141,0x808080,0xbebebe,0xffffff},
        {0x040b11,0x094742,0x03a473,0x95e854,0xffffff},
    };
    float shade = fmaxf(0, fminf(3.999f, value * 4));
    unsigned t = (unsigned)shade;
    float fraction = shade - t;
    unsigned a = stops[palette][t], b = stops[palette][t + 1], rgb = 0;
    for (unsigned shift = 0; shift <= 16; shift += 8) {
        float va = (a >> shift) & 255, vb = (b >> shift) & 255;
        rgb |= (unsigned)(va + (vb - va) * fraction) << shift;
    }
    return color565(rgb);
}

static int plot_y(float db)
{
    float fraction = (ref_top - db) / (ref_top - floor_db);
    return (int)(fmaxf(0, fminf(1, fraction)) * (spec_h - 1));
}

static void render(const receiver_settings_t *s, const receiver_status_t *d, unsigned n)
{
    if (!pixels || layout == 3) return;
    bool reset = refresh_plot || center_hz != last_drawn_center || span_hz != last_drawn_rate || n != fft_size;
    if (reset) {
        memset(pixels, 0, width * plot_h * sizeof(*pixels));
        fft_size = n;
        last_drawn_center = center_hz;
        last_drawn_rate = span_hz;
        refresh_plot = false;
    }
    if (waterfall_h > 1) {
        memmove(pixels + width * (spec_h + 1), pixels + width * spec_h,
                width * (waterfall_h - 1) * sizeof(*pixels));
    }
    unsigned shown = n / zoom, first = (n - shown) / 2;
    float span = (float)span_hz / zoom;
    float half_filter_px = span ? s->bandwidth * width / (2 * span) : 0;
    uint16_t ink = color565(ACCENT), grid = color565(0x243447), channel = color565(0x142838);
    for (unsigned j = 0; j < n; j++) {
        display_bins[j] = reset || !averaging ? bins[j] : 0.74f * display_bins[j] + 0.26f * bins[j];
        peaks[j] = reset || !peak_hold ? bins[j] : fmaxf(bins[j], peaks[j]);
    }
    for (unsigned x = 0; x < width; x++) {
        unsigned bin = first + x * shown / width;
        unsigned end = first + (x + 1) * shown / width;
        float power = display_bins[bin], peak = peaks[bin];
        for (unsigned b = bin + 1; b < end; b++) {
            power = fmaxf(power, display_bins[b]);
            peak = fmaxf(peak, peaks[b]);
        }
        if (waterfall_h) pixels[spec_h * width + x] = heat((power - floor_db) / (ref_top - floor_db));
        if (!spec_h) continue;
        bool in_channel = fabsf((float)x - width * 0.5f) < half_filter_px;
        bool vertical = x == width / 4 || x == 3 * width / 4 || x == width / 2;
        backgrounds[x] = vertical ? grid : in_channel ? channel : color565(0x101927);
        line_y[x] = plot_y(power);
        peak_rows[x] = plot_y(peak);
    }
    if (spec_h) {
        int noise_y = plot_y(d->noise_db);
        for (unsigned y = 0; y < spec_h; y++) {
            uint16_t *row = pixels + y * width;
            bool horizontal = y == spec_h / 4 || y == spec_h / 2 || y == 3 * spec_h / 4;
            if (horizontal) {
                for (unsigned x = 0; x < width; x++) row[x] = grid;
            } else {
                memcpy(row, backgrounds, width * sizeof(*row));
            }
            if ((int)y == noise_y) {
                for (unsigned x = 0; x < width; x++) if (x % 7 < 3) row[x] = color565(DIM);
            }
        }
        for (unsigned x = 0; x < width; x++) {
            int a = line_y[x ? x - 1 : 0], b = line_y[x];
            int start = a < b ? a : b, end = a > b ? a : b;
            for (int y = start; y <= end; y++) pixels[y * width + x] = ink;
            if (peak_hold) pixels[peak_rows[x] * width + x] = color565(WARN);
        }
    }
    lv_obj_invalidate(plot);
}

static void plot_click(lv_event_t *e)
{
    (void)e;
    if (!span_hz || !fft_size) return;
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    lv_area_t rect;
    lv_obj_get_coords(plot, &rect);
    int x = point.x - rect.x1;
    int64_t f = center_hz + ((int64_t)x - width / 2) * (int64_t)span_hz / (width * zoom);
    receiver_tune(f);
}

static void update(lv_timer_t *timer)
{
    if (returning_to_launcher) {
        if (recorder_busy()) {
            recorder_stop();
            recorder_replay_stop();
            return;
        }
        receiver_save_settings();
        esp_restart();
    }
    (void)timer;
    receiver_settings_t s;
    receiver_status_t d;
    receiver_get(&s, &d);
    lora_status_t lora;
    digital_status_t digital;
    receiver_lora_status(&lora);
    receiver_digital_status(&digital);
    scan_update(&s, &d, &lora);
    if (power_key_ready && board_power_key_pressed()) toggle_display();
    if (display_off) return;
    lv_label_set_text(lv_obj_get_child(scanner_button, 0),
                      d.paused ? "RX On" : scanning || lora.mode == LORA_SWEEP ? "Stop" : "Scan");
    uint32_t f = (d.replay || lora.mode != LORA_OFF) && d.applied_frequency ? d.applied_frequency : s.frequency;
    if (lora_note) {
        if (lora.mode == LORA_OFF) lv_label_set_text(lora_note, "Idle  |  ready to monitor");
        else if (lora.last_hit_hz) textf(lora_note, "%s%s  |  %.3f MHz\n%lu chirp candidate%s  |  Last %.3f MHz",
                    lora.simulation ? "SIM  |  " : "", lora.mode == LORA_SWEEP ? "SCAN" : "MONITOR",
                    lora.channel_hz / 1e6, (unsigned long)lora.hits, lora.hits == 1 ? "" : "s", lora.last_hit_hz / 1e6);
        else textf(lora_note, "%s%s  |  %.3f MHz\n%s", lora.simulation ? "SIM  |  " : "",
                   lora.mode == LORA_SWEEP ? "SCAN" : "MONITOR", lora.channel_hz / 1e6,
                   lora.probing ? "Waiting for a chirp preamble" : "Waiting for I/Q");
    }
    if (lora_payload) {
        if (lora.packets) textf(lora_payload, "%s\n%s\n%s", lora.packet_info, lora.payload_hex, lora.plain_text);
        else lv_label_set_text(lora_payload, lora.keys_loaded ? "LoRaWAN session loaded. Waiting for a packet." : "Waiting for a validated LoRa packet.");
    }
    const uint8_t voice_slots = d.streaming || d.simulation || d.replay ? digital.dmr_voice_slots : 0;
    char dmr_activity[58];
    snprintf(dmr_activity, sizeof(dmr_activity), "DMR  |  TS1 %s  |  TS2 %s",
             voice_slots & 1 ? "VOICE" : "idle", voice_slots & 2 ? "VOICE" : "idle");
    if (digital_note) {
        if (digital.mode == DIGITAL_DMR) {
            if (digital_voice_available(DIGITAL_DMR)) {
                static const char *const privacy[] = {"Waiting", "Clear", "Privacy bit"};
                textf(digital_note, "%s%s\nTS1 %s  |  TS2 %s\nClear voice PCM: %.1f s  |  Gaps %u",
                      d.replay ? "SD  |  " : d.simulation ? "SIM  |  " : "", dmr_activity,
                      voice_slots & 1 ? privacy[digital.dmr_privacy[0]] : "idle",
                      voice_slots & 2 ? privacy[digital.dmr_privacy[1]] : "idle",
                      digital.voice_samples / 48000.0, d.audio_starves);
            }
            else textf(digital_note, "%s%s\nVoice codec absent", d.replay ? "SD  |  " : d.simulation ? "SIM  |  " : "", dmr_activity);
        }
        else if (digital.mode == DIGITAL_NXDN48 || digital.mode == DIGITAL_NXDN96) {
            if (digital_voice_available(digital.mode)) {
                textf(digital_note, "%s  |  %s\nClear EHR PCM: %.1f s", digital_names[digital.mode],
                      d.replay ? "SD REPLAY" : d.simulation ? "SIMULATION" : digital.live && d.streaming ? "LIVE RF" : "Waiting for RF",
                      digital.voice_samples / 48000.0);
            } else {
                textf(digital_note, "%s\nVoice codec absent", digital_names[digital.mode]);
            }
        }
        else if (digital_voice_available(digital.mode)) {
            textf(digital_note, "%s  |  %s\n%s  |  Voice PCM %.1f s  |  Gaps %u", digital_names[digital.mode],
                  d.replay ? "SD REPLAY" : d.simulation ? "SIMULATION" : digital.live && d.streaming ? "LIVE RF" : "Waiting for RF",
                  digital.synced ? "Frame sync" : "Seeking sync", digital.voice_samples / 48000.0, d.audio_starves);
        }
        else if (digital.mode == DIGITAL_OFF) lv_label_set_text(digital_note, "Decoder idle");
        else textf(digital_note, "%s  |  %s", digital_names[digital.mode],
                   d.replay ? "SD REPLAY" : d.simulation ? "SIMULATION" : digital.live && d.streaming ? "LIVE RF" : "Waiting for RF");
        lv_label_set_text(digital_data, digital.text[0] ? digital.text :
                          digital.mode == DIGITAL_OFF ? "" : "Waiting for a valid frame");
    }
    if (d.streaming && !d.replay && !scanning && !recorder_busy() && !rtl_tcp_connected() &&
        fm_grid_suggestion(s.frequency) && (s.mode != WFM || s.bandwidth < 150000) &&
        digital.mode == DIGITAL_OFF && lora.mode == LORA_OFF)
        lv_obj_remove_flag(quick_wfm, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(quick_wfm, LV_OBJ_FLAG_HIDDEN);
    textf(freq, "%" PRIu32 ".%03" PRIu32 "%03" PRIu32 " MHz",
                          f / 1000000, f / 1000 % 1000, f % 1000);
    lv_label_set_text(live, d.replay ? "SD REPLAY" : d.simulation ? "SIM" : d.rsp1 ? "RSP1" : d.v4l ? "V4L" : d.connected ? "RTL OK" : "RTL USB");
    lv_obj_set_style_bg_color(connection_button, lv_color_hex((d.simulation || (d.rsp1 && (!d.streaming || !d.effective_sps))) ? WARN : d.connected ? ACTIVE : 0x202e40), 0);
    lv_obj_set_style_text_color(live, lv_color_hex(d.simulation || d.rsp1 || d.connected ? BG : TEXT), 0);
    lv_obj_set_style_bg_color(scanner_button, lv_color_hex(scanning ? 0x175467 : 0x202e40), 0);
    textf(details, "%s   |   BW %.3f kHz    |    STEP %.3f kHz    |    %d dBFS",
                          mode_names[s.mode], s.bandwidth / 1000.0, s.step / 1000.0, (int)d.signal_db);
    lv_bar_set_value(meter, d.streaming || d.simulation ? (int)d.signal_db : -100, LV_ANIM_OFF);
    textf(footer, "%.3f MSPS   |   FFT %u   |   %s%s",
                          s.rate / 1000000.0, s.fft, rtl_tcp_connected() ? "RTL-TCP exclusive" : scanning ? (scan_holding ? "Scan holding signal" : "Scanning") :
                          digital.mode == DIGITAL_DMR ? dmr_activity : scan_message ? scan_message :
                          d.streaming && !d.replay && digital.mode == DIGITAL_OFF && lora.mode == LORA_OFF &&
                          s.mode == NFM && fm_grid_suggestion(s.frequency) && !strncmp(d.message,"RSP1 stream started",19)
                          ? "FM broadcast? Mode > WFM" : d.message, d.audio_ready ? "" : "   |   No speaker");
    lv_label_set_text(lv_obj_get_child(mute_button, 0), s.volume ? "Mute" : "Unmute");
    textf(lv_obj_get_child(zoom_button, 0), "%ux", zoom);
    textf(slider_labels[0], "VOL %u%%", s.volume);
    textf(slider_labels[1], "SQL %d", s.squelch);
    if (s.gain == KSDR_GAIN_AUTO) lv_label_set_text(slider_labels[2], d.rsp1 ? "RF MID" : "RF AUTO");
    else textf(slider_labels[2], d.rsp1 ? "RF %d" : "RF %d dB", s.gain / 10);
    int values[] = {s.volume, s.squelch, s.gain == KSDR_GAIN_AUTO ? 0 : s.gain / 10 + 1};
    for (unsigned i = 0; i < 3; i++) {
        if (lv_slider_get_value(sliders[i]) != values[i]) lv_slider_set_value(sliders[i], values[i], LV_ANIM_OFF);
    }
    if (scan_list) render_scan();
    if (recordings_list) render_recordings();
    if (network_note || rec_note) {
        char note[128];
        if (network_note) {
            portal_status(note, sizeof(note));
            textf(network_note, "%s\n%s", note, portal_tuning_allowed() ? "Web tuning enabled" : "Monitor only");
        }
        if (rec_note) { recorder_status(note, sizeof(note)); lv_label_set_text(rec_note, note); }
    }
    if (diagnostic) {
        textf(diagnostic,
            "%s\n%04x:%04x  %s  %s\nUSB host %s   |   Bus %u   |   SDR %u\nActual RX %lu S/s   |   %.2f MB/s\nUSB errors %u   |   Short transfers %u\n"
            "Ring overruns %u   |   Starved USB blocks %u\nKnown dropped I/Q pairs %llu\n"
            "Restarts %u   |   Stream uptime %u s\nSpeaker peak %u / 32768 (last block)\nPCM gaps %u   |   Discarded %u   |   I2S errors %u\n"
            "Internal RAM %u KiB free\nLargest internal DMA block %u KiB\nPSRAM %u KiB free\nKSDR %s   |   Receive only",
            d.rsp1 ? "SDRplay RSP1 compatible" : d.v4l ? "RTL-SDR Blog V4L (R828S)" : d.product[0] ? d.product : "No supported receiver detected",
            d.vid, d.pid, d.profile, (d.connected || d.rsp1) ? (d.high_speed ? "High speed" : "Full speed") : "",
            d.usb_host_ready ? "ready" : "off", d.usb_bus_devices, d.usb_rtl_candidates,
            (unsigned long)d.effective_sps, d.effective_sps * 0.000002,
            d.usb_errors, d.short_transfers, d.overruns, d.starved_blocks, (unsigned long long)d.dropped_pairs,
            d.reconnects, d.uptime_ms / 1000, d.output_peak, d.audio_starves, d.audio_drops, d.audio_errors,
            (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
            (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) / 1024),
            (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024), esp_app_get_description()->version);
    }
    unsigned n = !bins ? 0 : receiver_spectrum(bins, KSDR_FFT_MAX, &sequence, &center_hz, &span_hz);
    update_panorama(n, &s, &d);
    if (n) {
        render(&s, &d, n);
        float half = span_hz / (2.0f * zoom);
        textf(axis, "%.3f MHz     |     %.3f MHz     |     %.3f MHz     |     %d to %d dBFS",
                              (center_hz - half) / 1000000, center_hz / 1000000.0,
                              (center_hz + half) / 1000000, floor_db, ref_top);
    } else if ((!d.streaming && !d.simulation && !d.replay) && fft_size) {
        fft_size = 0;
        restore_plot();
        lv_label_set_text(axis, "Waiting for I/Q");
    }
}

static void make_sliders(lv_obj_t *parent)
{
    static const int min[] = {0, -100, 0}, max[] = {100, -10, 50};
    for (unsigned i = 0; i < 3; i++) {
        lv_obj_t *group = lv_obj_create(parent);
        panel(group, PANEL);
        lv_obj_set_flex_grow(group, 1);
        lv_obj_set_height(group, 58);
        lv_obj_set_style_pad_hor(group, 14, 0);
        lv_obj_set_style_pad_ver(group, 5, 0);
        slider_labels[i] = label(group, "", DIM);
        sliders[i] = lv_slider_create(group);
        lv_obj_set_size(sliders[i], lv_pct(96), 10);
        lv_obj_align(sliders[i], LV_ALIGN_BOTTOM_MID, 0, -8);
        lv_obj_set_style_bg_color(sliders[i], lv_color_hex(ACCENT), LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(sliders[i], lv_color_hex(TEXT), LV_PART_KNOB);
        lv_slider_set_range(sliders[i], min[i], max[i]);
        lv_obj_add_event_cb(sliders[i], slider_changed, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
    }
}

void ui_start(void)
{
    if (!ksdiy_lvgl_lock(1000)) return;
    lv_obj_t *screen = lv_obj_create(NULL);
    lv_screen_load(screen);
    int w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
    width = w - 24;
    plot_h = h > 500 ? PLOT_H_MAX : 160;
    spec_h = plot_h * 3 / 5;
    waterfall_h = plot_h - spec_h;
    panel(screen, BG);
    lv_obj_set_style_text_font(screen, &lv_font_montserrat_16, 0);
    lv_obj_set_style_pad_all(screen, 12, 0);
    lv_obj_set_style_pad_row(screen, 5, 0);
    lv_obj_set_flex_flow(screen, LV_FLEX_FLOW_COLUMN);
    lv_obj_t *r = row(screen, 34, w > 500 ? 8 : 4);
    lv_obj_t *brand = label(r, "KSDR", ACCENT);
    lv_obj_set_style_text_font(brand, &lv_font_montserrat_20, 0);
    lv_obj_set_flex_grow(brand, 1);
    connection_button = button(r, "RTL USB", DIAG, 78, 34);
    live = lv_obj_get_child(connection_button, 0);
    button(r, "Digital", DIGITAL_MENU, w > 500 ? 74 : 63, 34);
    button(r, "Portal", NETWORK, 67, 34);
    button(r, "REC", RECORD, w > 500 ? 57 : 43, 34);
    button(r, "Settings", TOOLS, w > 500 ? 92 : 79, 34);

    lv_obj_t *info = lv_obj_create(screen);
    panel(info, PANEL);
    lv_obj_set_size(info, lv_pct(100), 90);
    lv_obj_set_style_pad_all(info, 8, 0);
    freq = label(info, "98.800000 MHz", TEXT);
    lv_obj_set_style_text_font(freq, &lv_font_montserrat_32, 0);
    lv_obj_add_flag(freq, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(freq, 8);
    lv_obj_add_event_cb(freq, do_action, LV_EVENT_CLICKED, (void *)KEYPAD);
    quick_wfm = button(info, "Use WFM", FM_EXACT, 117, 38);
    lv_obj_align(quick_wfm, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(quick_wfm, lv_color_hex(0x006488), 0);
    lv_obj_add_flag(quick_wfm, LV_OBJ_FLAG_HIDDEN);
    details = label(info, "", DIM);
    lv_obj_align(details, LV_ALIGN_TOP_LEFT, 1, 39);
    meter = lv_bar_create(info);
    lv_bar_set_range(meter, -100, 0);
    lv_obj_set_size(meter, lv_pct(100), 5);
    lv_obj_align(meter, LV_ALIGN_BOTTOM_MID, 0, -3);
    lv_obj_set_style_bg_color(meter, lv_color_hex(ACTIVE), LV_PART_INDICATOR);

    plot = lv_canvas_create(screen);
    pixels = heap_caps_calloc(width * plot_h, sizeof(*pixels), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bins = heap_caps_malloc(3 * KSDR_FFT_MAX * sizeof(float), MALLOC_CAP_SPIRAM);
    if (pixels && bins && width <= MAX_W) {
        display_bins = bins + KSDR_FFT_MAX;
        peaks = display_bins + KSDR_FFT_MAX;
        lv_canvas_set_buffer(plot, pixels, width, plot_h, LV_COLOR_FORMAT_RGB565);
        lv_obj_add_flag(plot, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(plot, plot_click, LV_EVENT_CLICKED, NULL);
    } else {
        free(pixels);
        free(bins);
        pixels = NULL;
        bins = NULL;
        lv_obj_add_flag(plot, LV_OBJ_FLAG_HIDDEN);
    }
    axis = label(screen, pixels ? "Waiting for I/Q" : "Spectrum buffer unavailable", DIM);
    lv_obj_set_width(axis, lv_pct(100));
    lv_label_set_long_mode(axis, LV_LABEL_LONG_CLIP);
    controls = row(screen, 58, 6);
    make_sliders(controls);

    r = row(screen, 46, 4);
    int button_w = (width - 8 * 4) / 9;
    button(r, "-", DOWN, button_w, 42);
    button(r, "+", UP, button_w, 42);
    button(r, "Mode", MODE, button_w, 42);
    button(r, "Band", BAND, button_w, 42);
    button(r, "Mem", MEM, button_w, 42);
    scanner_button = button(r, "Scan", SCANNER, button_w, 42);
    button(r, "BW", FILTER, button_w, 42);
    mute_button = button(r, "Mute", MUTE, button_w, 42);
    zoom_button = button(r, "1x", ZOOM, button_w, 42);
    footer = label(screen, "", DIM);
    lv_obj_set_width(footer, lv_pct(100));
    lv_label_set_long_mode(footer, LV_LABEL_LONG_CLIP);
    power_key_ready = board_power_key_init() == ESP_OK;
    lv_timer_create(update, 95, NULL);
    update(NULL);
    ksdiy_lcd_set_brightness(DISPLAY_BRIGHTNESS);
    ksdiy_lvgl_unlock();
}
