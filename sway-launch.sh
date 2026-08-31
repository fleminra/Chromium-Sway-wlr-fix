#!/bin/sh
exec env LD_PRELOAD="$(cd "$(dirname "$0")" && pwd)/sway_wlr_fix.so" sway "$@"
