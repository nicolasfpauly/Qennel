#!/bin/sh
set -eu
cc -target arm64-apple-macosx13.0 -O2 -fwrapv -DOP1_HOST -Idsp -r Preview.c dsp/plugins/*/*_src_*.c dsp/plugins/reactor/reactor.c -o build/Preview.o
