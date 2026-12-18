#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cc -O2 -c main/dsp.c -o "$tmp/dsp.o"
c++ -std=c++17 -O2 -Wall -Wextra -Werror -I main -I components/esp_rtl_sdr/private tests/rsp1_test.cpp "$tmp/dsp.o" -lm -o "$tmp/test"
"$tmp/test"
