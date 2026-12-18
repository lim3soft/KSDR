#include "lvgl.h"
#include "receiver.h"
#include "portal.h"
#include "digital.h"
#include "lora.h"
#include "recorder.h"
#include "esp_app_desc.h"
#include "nvs.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned width, height, frame;
static uint16_t image[800 * 800], draw[800 * 100];
static receiver_settings_t state = {.frequency=98800000,.rate=1024000,.bandwidth=190000,
    .step=100000,.fft=2048,.mode=WFM,.volume=55,.squelch=-100,.gain=-1};
static receiver_status_t status = {.simulation=true,.audio_ready=true,.signal_db=-29,.noise_db=-83,
    .message="Simulation - generated I/Q"};
static unsigned portal_mode;
static bool web_tuning;
static bool recording;
static const esp_app_desc_t desc = {.version="0.5.9-voice"};
static lora_status_t lora;
static digital_status_t digital;
bool receiver_lora_start(lora_mode_t mode, unsigned bw,unsigned sf,bool inverted,bool continuous)
{
    (void)inverted;
    lora=(lora_status_t){.mode=mode,.bandwidth=bw,.sf=sf,.channel_hz=state.frequency + 2*bw,.last_hit_hz=state.frequency + 2*bw,
                         .hits=1,.simulation=true,.probing=true,.continuous=continuous};
    return true;
}
bool receiver_lora_keys(const char *a,const char *b,const char *c) {(void)a;(void)b;(void)c;return true;}
void receiver_lora_clear_keys(void) {}
void receiver_lora_stop(void) {lora.mode=LORA_OFF;}
void receiver_lora_status(lora_status_t *out) {*out=lora;}
bool receiver_digital_start(digital_mode_t mode)
{
    digital=(digital_status_t){.mode=mode,.updates=1};
    const char *text=mode==DIGITAL_APRS?"N0CALL-9  >  APRS\n>KSDR packet test":
                     mode==DIGITAL_P25?"NAC 0x293   |   DUID 0x5\nValidated NIDs: 9":
                     "Simulated frame metadata";
    snprintf(digital.text,sizeof(digital.text),"%s",text);
    return true;
}
static dmr_slot_t test_slot;
void digital_dmr_select_slot(dmr_slot_t slot) {test_slot=slot;}
dmr_slot_t digital_dmr_slot(void) {return test_slot;}
static bool fixture_voice;
bool digital_voice_available(digital_mode_t mode) {return fixture_voice && mode==DIGITAL_DMR;}
void receiver_digital_stop(void) {digital=(digital_status_t){0};}
void receiver_digital_status(digital_status_t *out) {*out=digital;}
static unsigned scan_count, known_joins, open_joins;
static bool forgot;
const esp_app_desc_t *esp_app_get_description(void) {return &desc;}
bool esp_rtl_sdr_normalize_frequency(uint32_t hz, uint32_t *actual) {*actual=hz;return true;}
size_t heap_caps_get_free_size(unsigned caps) {(void)caps;return 0;}
void esp_restart(void) {}
esp_err_t nvs_open(const char *k,int m,nvs_handle_t *h) {(void)k;(void)m;*h=1;return 0;}
esp_err_t nvs_set_u8(nvs_handle_t h,const char *k,uint8_t v) {(void)h;(void)k;(void)v;return 0;}
esp_err_t nvs_commit(nvs_handle_t h) {(void)h;return 0;}
void nvs_close(nvs_handle_t h) {(void)h;}
void receiver_get(receiver_settings_t *s,receiver_status_t *d) {if(s)*s=state;if(d)*d=status;}
bool receiver_tune(int64_t hz) {state.frequency=hz;status.applied_frequency=hz;return true;}
bool receiver_set(const receiver_settings_t *s) {state=*s;return true;}
void receiver_simulate(bool enabled) {status.simulation=enabled;}
void receiver_retry(void) {}
void receiver_set_paused(bool paused) {status.paused=paused;status.streaming=!paused;}
static bool power_event;
unsigned char backlight;
esp_err_t board_power_key_init(void) {return 0;}
bool board_power_key_pressed(void) {bool pressed=power_event;power_event=false;return pressed;}
bool receiver_save_memory(void) {return true;}
bool receiver_recall_memory(void) {return true;}
void portal_allow_tuning(bool allow) {web_tuning=allow;}
bool portal_tuning_allowed(void) {return web_tuning;}
bool portal_enable(bool on) {portal_mode=on;return true;}
bool portal_wifi_off(void) {portal_mode=0;return true;}
bool portal_join(const char *ssid,const char *password,bool hidden)
{
    if (!strcmp(ssid,"Guest Wi-Fi") && !password[0] && !hidden) open_joins++;
    return true;
}
bool portal_rejoin(const char *ssid)
{
    if (strcmp(ssid,"Home Wi-Fi")) return false;
    known_joins++;
    return true;
}
bool portal_forget_all(void) {forgot=true;return true;}
bool portal_scan(void) {scan_count++;return true;}
unsigned portal_saved(char ssids[KSDR_WIFI_PROFILES_MAX][33])
{
    if (forgot) return 0;
    strcpy(ssids[0],"Home Wi-Fi");
    return 1;
}
void portal_scan_result(portal_scan_result_t *out)
{
    if (scan_count == 1) {
        *out = (portal_scan_result_t){.state=WIFI_SCAN_ERROR,.generation=scan_count,
                                      .error="Wi-Fi scan start failed: ESP_FAIL"};
        return;
    }
    *out=(portal_scan_result_t){.state=WIFI_SCAN_READY,.generation=scan_count,.count=4,.points={
        {.ssid="Home Wi-Fi",.rssi=-43,.security=PORTAL_WIFI_PERSONAL,.saved=true},
        {.ssid="Workshop",.rssi=-56,.security=PORTAL_WIFI_PERSONAL},
        {.ssid="Guest Wi-Fi",.rssi=-68,.security=PORTAL_WIFI_OPEN},
        {.ssid="Enterprise",.rssi=-72,.security=PORTAL_WIFI_UNSUPPORTED},
    }};
}
void portal_status(char *out,size_t n) {
    snprintf(out,n,"%s",portal_mode==2?"LAN  |  https://192.168.1.42":portal_mode?"BSVV-SDR  |  https://192.168.4.1":"Portal off");
}
bool recorder_start(unsigned kind,uint32_t hz,uint32_t rate) {(void)kind;(void)hz;(void)rate;recording=true;return true;}
void recorder_status(char *out,size_t n) {snprintf(out,n,"%s",recording?"/sdcard/KSDR/000_98800000.wav":"Ready. Files are saved under /sdcard/KSDR.");}
void recorder_stop(void) {recording=false;}

unsigned receiver_spectrum(float *out,unsigned capacity,uint32_t *seq,uint32_t *center,uint32_t *span)
{
    if (capacity < state.fft) return 0;
    uint32_t random = ++frame;
    for(unsigned i=0;i<state.fft;i++) {
        float x=i/(float)state.fft, y=0;
        random=random*1664525u+1013904223u;
        static const float peaks[] = {.15f,.31f,.50f,.68f,.85f};
        static const float powers[] = {22,16,58,34,23};
        for(unsigned j=0;j<5;j++) {
            float df=(x-peaks[j])/(j==2?.019f:.006f);
            y+=powers[j]*expf(-df*df)*(0.83f+0.12f*sinf(i*0.49f+frame*0.08f));
        }
        out[i]=-87+y+(float)(random>>28)*0.65f+2*sinf(x*14+frame*.09f);
    }
    ++*seq;
    *center=state.frequency;
    *span=state.rate;
    return state.fft;
}
static void flush(lv_display_t *display,const lv_area_t *a,uint8_t *pixel)
{
    unsigned w=a->x2-a->x1+1;
    for(int y=a->y1;y<=a->y2;y++) memcpy(image+y*width+a->x1,pixel+(y-a->y1)*2*w,2*w);
    lv_display_flush_ready(display);
}
static lv_obj_t *find_button(lv_obj_t *root,const char *text)
{
    if (lv_obj_check_type(root,&lv_label_class) && !strcmp(lv_label_get_text(root),text)) return lv_obj_get_parent(root);
    for (unsigned i=0;i<lv_obj_get_child_count(root);i++) {
        lv_obj_t *got=find_button(lv_obj_get_child(root,i),text);
        if(got)return got;
    }
    return NULL;
}
static void tick(unsigned count)
{
    while(count--) {lv_tick_inc(100);lv_timer_handler();lv_refr_now(NULL);}
}
static void click(const char *name)
{
    lv_obj_t *button=find_button(lv_layer_top(),name);
    if(!button)button=find_button(lv_screen_active(),name);
    if(!button) {fprintf(stderr,"Missing control %s\n",name);exit(2);}
    lv_obj_send_event(button,LV_EVENT_CLICKED,NULL);
    tick(3);
}
LV_FONT_DECLARE(myFont_24);

static lv_obj_t *find_keyboard(lv_obj_t *root)
{
    if (lv_obj_check_type(root, &lv_keyboard_class)) return root;
    for (unsigned i = 0; i < lv_obj_get_child_count(root); ++i) {
        lv_obj_t *keyboard = find_keyboard(lv_obj_get_child(root, i));
        if (keyboard) return keyboard;
    }
    return NULL;
}

static lv_obj_t *find_continuous_checkbox(lv_obj_t *root)
{
    if (lv_obj_check_type(root, &lv_checkbox_class) &&
        !strcmp(lv_checkbox_get_text(root), "Keep moving on signals")) return root;
    for (unsigned i=0; i<lv_obj_get_child_count(root); ++i) {
        lv_obj_t *checkbox = find_continuous_checkbox(lv_obj_get_child(root,i));
        if (checkbox) return checkbox;
    }
    return NULL;
}

static void enable_continuous(void)
{
    lv_obj_t *checkbox = find_continuous_checkbox(lv_layer_top());
    assert(checkbox);
    lv_obj_add_state(checkbox, LV_STATE_CHECKED);
    lv_obj_send_event(checkbox, LV_EVENT_VALUE_CHANGED, NULL);
    tick(2);
}

static void check_keyboard_icons(void)
{
    static const char *const icons[] = {
        LV_SYMBOL_BACKSPACE, LV_SYMBOL_NEW_LINE, LV_SYMBOL_OK,
        LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT, LV_SYMBOL_KEYBOARD
    };
    lv_obj_t *keyboard = find_keyboard(lv_layer_top());
    assert(keyboard);
    const lv_font_t *font = lv_obj_get_style_text_font(keyboard, LV_PART_ITEMS);
    for (unsigned i = 0; i < sizeof(icons) / sizeof(icons[0]); ++i) {
        const unsigned char *utf8 = (const unsigned char *)icons[i];
        uint32_t codepoint = ((utf8[0] & 0x0f) << 12) | ((utf8[1] & 0x3f) << 6) | (utf8[2] & 0x3f);
        lv_font_glyph_dsc_t glyph;
        assert(lv_font_get_glyph_dsc(font, &glyph, codepoint, 0));
        assert(!glyph.is_placeholder && glyph.box_w > 0 && glyph.box_h > 0);
    }
}

static void capture(const char *dir,const char *name)
{
    char path[512];
    snprintf(path,sizeof(path),"%s/%s.ppm",dir,name);
    FILE *out=fopen(path,"wb");
    if(!out)exit(2);
    fprintf(out,"P6\n%u %u\n255\n",width,height);
    for(unsigned i=0;i<width*height;i++){
        uint16_t p=image[i];
        unsigned char rgb[]={(p>>11)*255/31,((p>>5)&63)*255/63,(p&31)*255/31};
        fwrite(rgb,1,3,out);
    }
    fclose(out);
}
int main(int argc,char **argv)
{
    if(argc!=3)return 2;
    bool portrait=!strcmp(argv[2],"portrait");
    width=portrait?480:800;height=portrait?800:480;
    lv_init();
    lv_display_t *display=lv_display_create(width,height);
    lv_display_set_color_format(display,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display,draw,NULL,width*100*2,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display,flush);
    lv_display_set_theme(display,lv_theme_default_init(display,lv_color_hex(0x00c8ff),lv_color_hex(0xff7518),true,&myFont_24));
    ui_start();tick(138);
    capture(argv[1],portrait?"02-receiver-portrait":"01-receiver-landscape");
    if(getenv("KSDR_GALLERY")) {
        if(portrait) return 0;
        const char *menus[]={"Mode","Band","Digital","REC","Settings"};
        for(unsigned i=0;i<5;i++){click(menus[i]);capture(argv[1],menus[i]);click("Close");}
        click("Settings");click("About");capture(argv[1],"About");return 0;
    }
    if(portrait) {
        click("Portal");click("Enter SSID");check_keyboard_icons();
        capture(argv[1],"31-wifi-keyboard-portrait");click("Close");
        click("Digital");click("LoRa channels");capture(argv[1],"27-lora-portrait");
        click("LoRaWAN keys");check_keyboard_icons();
        capture(argv[1],"32-lorawan-keyboard-portrait");
        return 0;
    }
    assert(lora.mode == LORA_OFF);
    click("Scan");click("Start scan");
    assert(find_button(lv_layer_top(),"Turn off Simulation in Settings to scan live signals."));
    click("Close");
    status.simulation=false;
    click("Scan");click("Start scan");
    assert(find_button(lv_layer_top(),"Connect the SDR dongle to the USB host port."));
    click("Close");
    status.connected=true;
    click("Scan");click("Start scan");
    assert(find_button(lv_layer_top(),"Waiting for live I/Q. Simulation - generated I/Q"));
    click("Close");
    status.streaming=true;
    status.signal_db=-100;
    tick(2);
    lv_obj_t *connection=find_button(lv_screen_active(),"RTL OK");
    assert(connection && lv_color_to_u32(lv_obj_get_style_bg_color(connection,0))==0xff00e5a0);
    capture(argv[1],"34-rtl-connected");
    status.usb_host_ready=true;
    status.usb_bus_devices=status.usb_rtl_candidates=1;
    click("RTL OK");
    assert(find_button(lv_layer_top(),"Retry USB"));
    capture(argv[1],"36-usb-diagnostics");
    click("Retry USB");
    click("Scan");capture(argv[1],"35-auto-scan");
    lora.mode=LORA_MONITOR;
    click("Start scan");
    assert(lora.mode==LORA_OFF && state.frequency==87500000);
    tick(3);
    assert(state.frequency==87600000);
    power_event=true;tick(1);
    assert(backlight==0 && status.streaming);
    status.signal_db=-30;
    tick(25);
    assert(state.frequency==87600000);
    status.signal_db=-100;
    tick(16);
    assert(state.frequency==87700000);
    assert(backlight==0);
    power_event=true;tick(1);
    assert(backlight==200);
    click("Stop");
    uint32_t stopped=state.frequency;
    tick(10);
    assert(state.frequency==stopped);
    status.signal_db=-25;
    click("Scan");enable_continuous();
    capture(argv[1],"38-continuous-scan");
    click("Start scan");
    tick(3);
    assert(state.frequency==87600000);
    click("Stop");
    click("Scan");click("Stop RX");assert(status.paused);
    click("RX On");assert(!status.paused);
    status.connected=status.streaming=false;
    tick(2);
    assert(find_button(lv_screen_active(),"RTL USB"));
    status.simulation=true;
    status.signal_db=-29;
    state.frequency=98800000;
    tick(2);
    click("Settings");capture(argv[1],"03-settings");
    click("Display");capture(argv[1],"04-orientation");click("Close");
    click("Settings");click("About");capture(argv[1],"05-about");click("Close");
    click("REC");capture(argv[1],"06-sd-recording");click("Audio WAV");capture(argv[1],"07-sd-recording-active");click("Close");
    click("Portal");capture(argv[1],"08-portal-disabled");
    click("Allow web tuning");assert(web_tuning);
    click("Monitor only");assert(!web_tuning);
    click("Enable portal");capture(argv[1],"09-portal-hotspot");
    portal_mode=2;tick(3);capture(argv[1],"10-portal-lan");
    click("Enter SSID");check_keyboard_icons();capture(argv[1],"11-portal-wifi-setup");click("Close");
    click("Portal");click("Scan networks");
    assert(find_button(lv_layer_top(),"Wi-Fi scan start failed: ESP_FAIL"));
    capture(argv[1],"33-wifi-scan-error");
    click("Scan again");assert(scan_count == 2);
    capture(argv[1],"21-wifi-scan");
    click("Home Wi-Fi   |   -43 dBm   |   Saved");assert(known_joins == 1);
    click("Scan networks");click("Workshop   |   -56 dBm   |   Secured");
    check_keyboard_icons();capture(argv[1],"22-wifi-scan-password");click("Close");
    click("Portal");click("Scan networks");click("Guest Wi-Fi   |   -68 dBm   |   Open");
    assert(open_joins == 1);
    click("Saved networks");capture(argv[1],"23-wifi-saved");
    click("Home Wi-Fi");assert(known_joins == 2);
    click("Saved networks");click("Forget all");click("Forget all networks");
    assert(forgot);click("Close");
    click("Mode");capture(argv[1],"12-demodulation");click("Close");
    click("Band");capture(argv[1],"13-band-presets");click("Close");
    click("Mem");capture(argv[1],"14-quick-memory");click("Close");
    click("Settings");click("Diagnostics");capture(argv[1],"15-diagnostics");click("Close");
    lv_obj_t *f=find_button(lv_screen_active(),"98.800000 MHz");
    if(f){lv_obj_send_event(lv_obj_get_child(f,0),LV_EVENT_CLICKED,NULL);tick(3);capture(argv[1],"16-frequency-keypad");}
    click("Close");
    click("Digital");capture(argv[1],"24-digital-radio");
    click("DMR");
    digital.dmr_voice_slots=3;
    tick(2);
    assert(find_button(lv_layer_top(),"SIM  |  DMR  |  TS1 VOICE  |  TS2 VOICE\nVoice codec absent"));
    lv_obj_t *slot_row=find_button(lv_layer_top(),"DMR audio slot");
    assert(slot_row);
    lv_obj_t *picker=lv_obj_get_child_by_type(slot_row,0,&lv_dropdown_class);
    assert(picker);
    lv_dropdown_set_selected(picker,DMR_SLOT_2);
    lv_obj_send_event(picker,LV_EVENT_VALUE_CHANGED,NULL);
    assert(test_slot==DMR_SLOT_2);
    fixture_voice=true;
    digital.dmr_privacy[0]=2;
    digital.dmr_privacy[1]=1;
    digital.voice_samples=48000;
    tick(2);
    assert(find_button(lv_layer_top(),"SIM  |  DMR  |  TS1 VOICE  |  TS2 VOICE\nTS1 Privacy bit  |  TS2 Clear\nClear voice PCM: 1.0 s"));
    capture(argv[1],"37-dmr-slot");
    lv_dropdown_set_selected(picker,DMR_SLOT_1);
    lv_obj_send_event(picker,LV_EVENT_VALUE_CHANGED,NULL);
    assert(test_slot==DMR_SLOT_1);
    click("APRS");capture(argv[1],"25-aprs-decoder");
    click("P25 Phase 1");capture(argv[1],"28-p25-phase-1");
    state.frequency=915000000;tick(3);
    click("LoRa channels");capture(argv[1],"26-lora-monitor");
    enable_continuous();click("Scan 8 channels");assert(lora.continuous);capture(argv[1],"29-lora-scan-active");
    click("LoRaWAN keys");check_keyboard_icons();capture(argv[1],"30-lorawan-keys");
    return 0;
}

size_t heap_caps_get_largest_free_block(unsigned caps) { (void)caps; return 0; }

// Offline host fixtures. These definitions are never linked into the firmware.
bool receiver_select_analog(const receiver_settings_t *s) { receiver_digital_stop();receiver_lora_stop();return receiver_set(s); }
bool rtl_tcp_connected(void) {return false;}
static bool tcp;
bool rtl_tcp_enabled(void) {return tcp;}
bool rtl_tcp_enable(bool enabled) {tcp=enabled;return true;}
bool recorder_busy(void) {return recording;}
bool recorder_channels_csv(bool importing) {return false;}
bool recorder_clip(uint32_t hz,uint32_t rate) {return recorder_start(REC_IQ,hz,rate);}
void recorder_replay_stop(void) {}
bool recorder_play(const char *name) {return false;}
bool recorder_list_request(void) {return false;}
unsigned recorder_list(char names[][REC_NAME_MAX],unsigned capacity,uint32_t *revision) {return 0;}
static bool legacy;
bool receiver_rsp_legacy(void) {return legacy;}
void receiver_rsp_select(bool b) {legacy=b;}
void receiver_save_settings(void) {}
unsigned receiver_channel_count(void) {return 0;}
bool receiver_channel_get(unsigned i, receiver_channel_t *c) {return false;}
bool receiver_channel_delete(unsigned i) {return false;}
bool receiver_channel_apply(const receiver_channel_t *c) {return false;}
bool receiver_channel_write(unsigned i,const receiver_channel_t *c) {return false;}
