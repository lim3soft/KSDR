#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
# Exercise production start/stop and persistence code with a standalone live source.
cat >"$tmp/test.c" <<'C'
#include "analog_return.h"
#include "fm_preset.h"
#include <assert.h>
#define xSemaphoreTake(a,b) ((void)0)
#define xSemaphoreGive(a) ((void)0)
#define rtl_tcp_connected() false
#define LORA_OFF 0
static struct { int mode; bool probing; } lora_request,lora_status;
static unsigned revision,lora_revision;
static bool pause_requested;
static receiver_status_t status={.streaming=true};
static receiver_settings_t settings;
C
sed -n '/^static digital_mode_t digital_request;/,/^static aprs_decoder_t aprs_decoder;/{ /aprs_decoder_t/d; p; }
 /^bool receiver_digital_start(/,/^}/p
 /^void receiver_digital_stop(/,/^}/p' main/receiver.c >>"$tmp/test.c"
cat >>"$tmp/test.c" <<'C'
int main(void) {
    settings=(receiver_settings_t){.frequency=102632702,.mode=WFM,.bandwidth=190000,.volume=37};
    assert(fm_grid_suggestion(settings.frequency)==102600000);
    assert(receiver_digital_start(DIGITAL_DMR));
    assert(settings.mode==NFM && settings.bandwidth==12500);
    assert(receiver_digital_start(DIGITAL_NXDN48));
    assert(settings.bandwidth==6250);
    settings.frequency=102600000;
    settings.volume=42;
    receiver_settings_t saved=persistent_settings();
    assert(saved.mode==WFM && saved.bandwidth==190000 && saved.frequency==102600000);
    assert(settings.mode==NFM);
    receiver_digital_stop();
    assert(settings.mode==WFM && settings.bandwidth==190000 && settings.volume==42);
    assert(settings.frequency==102600000 && digital_request==DIGITAL_OFF);
    settings.mode=NFM; settings.bandwidth=25000;
    assert(receiver_digital_start(DIGITAL_NXDN48));
    receiver_digital_stop();
    assert(settings.mode==NFM && settings.bandwidth==25000);
    puts("Digital start, decoder change, analogue persistence and WFM/NFM restoration passed.");
}
C
cc -std=c11 -Wall -Wextra -Werror -I main -I tests/ui_snapshot/include "$tmp/test.c" main/dsp.c -lm -o "$tmp/test"
"$tmp/test"
