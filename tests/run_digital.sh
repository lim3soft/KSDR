#!/usr/bin/env sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cc -std=c11 -O2 -Wall -Wextra -Werror -I main -I components/lorarx -fsigned-char -Wno-parentheses -Wno-unused-parameter -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable tests/lora_test.c main/lora.c components/lorarx/lorarx_core.c -lm -o "$tmp/lora"
cc -std=c11 -O2 -Wall -Wextra -Werror -I main tests/aprs_test.c main/aprs.c -lm -o "$tmp/aprs"
c++ -std=c++17 -O2 -Ddsdcc_STATIC -I main -I components/dsdcc tests/digital_test.cpp \
    main/digital.cpp components/dsdcc/*.cpp -o "$tmp/digital"
"$tmp/lora"
"$tmp/aprs"
"$tmp/digital" "$@"
