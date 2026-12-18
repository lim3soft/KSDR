#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || ! -d $1 ]]; then
    printf 'Usage: %s /absolute/path/to/mbelib\n' "$0" >&2
    exit 2
fi
codec=$(cd -- "$1" && pwd -P)
project=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
if [[ ! -f "$codec/mbelib.h" || ! -f "$codec/ambe3600x2450.c" ]]; then
    printf 'The codec directory must contain the mbelib source tree.\n' >&2
    exit 2
fi
if ! command -v idf.py >/dev/null; then
    printf 'Activate the ESP-IDF 5.5.5 environment first.\n' >&2
    exit 2
fi
cd -- "$project"
idf.py -B build-voice -D SDKCONFIG=sdkconfig.v020 -D KSDR_MBELIB_DIR="$codec" build
printf 'Launcher app image: %s/build-voice/ksdr.bin\n' "$project"
