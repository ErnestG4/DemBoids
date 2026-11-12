#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# Builds the timing probe for the FM-1's CPU, once with the voice in flash and once in RAM.
#   build.sh EVENTS.c OUT_DIR
set -e
TC="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
HERE="$(cd "$(dirname "$0")" && pwd)"
CC="$TC/pi32v2/bin/clang -target pi32v2 -mcpu=r3 -mfprev1 -O2 -ffunction-sections -fdata-sections -fno-builtin -ffreestanding -Wall -I$HERE/.."
for where in flash ram; do
    O="$2/$where"; mkdir -p "$O"
    if [ "$where" = ram ]; then F=-DPROBE_RAM; PLACE='RAM AT > XIP'; else F=; PLACE=XIP; fi
    sed "s/RAM_OR_XIP/$PLACE/" "$HERE/probe.ld" > "$O/probe.ld"
    $CC $F -c "$HERE/crt0.S" -o "$O/crt0.o"
    $CC $F -c "$HERE/probe.c" -o "$O/probe.o"
    $CC $F -c "$HERE/../dem_voice.c" -o "$O/dem_voice.o"
    $CC $F -c "$1" -o "$O/events.o"
    "$TC/pi32v2/bin/ld" -T "$O/probe.ld" "$O/crt0.o" "$O/probe.o" "$O/dem_voice.o" "$O/events.o" "$TC/pi32v2/lib/libcompiler-rt.a" -o "$O/probe.elf"
    # this objcopy takes one section at a time; .voice is loaded straight after .text
    "$TC/common/bin/objcopy" -O binary -j .text "$O/probe.elf" "$O/text.bin"
    "$TC/common/bin/objcopy" -O binary -j .voice "$O/probe.elf" "$O/voice.bin"
    # the file starts at flash's own start, and the image is linked 0x120 bytes in
    head -c 288 /dev/zero > "$O/pad.bin"
    cat "$O/pad.bin" "$O/text.bin" "$O/voice.bin" > "$O/probe.bin"
done
