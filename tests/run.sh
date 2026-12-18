#!/usr/bin/env sh
set -eu
cd "$(dirname "$0")"
out="$(mktemp)"
trap 'rm -f "$out"' EXIT
cc -std=c11 -O2 -Wall -Wextra -Werror -I../main dsp_test.c ../main/dsp.c -lm -o "$out"
"$out"
