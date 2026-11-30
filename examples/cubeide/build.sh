#!/bin/sh
# Builds the four CubeIDE example projects from the command line, the same
# way STM32CubeIDE's managed build does, and packs the applications into
# .fota images. Useful for CI or without the IDE.
#
#   ./build.sh                  uses arm-none-eabi-gcc from PATH
#   CROSS=/opt/gcc/bin/arm-none-eabi- ./build.sh
#
# Output goes to <project>/cli-build/.
set -e
cd "$(dirname "$0")"
HERE=$(pwd)
REPO=$(cd ../.. && pwd)
CROSS=${CROSS:-arm-none-eabi-}
CPU="-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb"

build() {
    P=$HERE/$1
    PART=$2
    OPT=$3
    EXTRA=$4
    OUT=$P/cli-build
    rm -rf "$OUT"
    mkdir -p "$OUT"
    INC="-I$P/Core/Inc -I$P/Drivers/STM32F4xx_HAL_Driver/Inc -I$P/Drivers/STM32F4xx_HAL_Driver/Inc/Legacy \
         -I$P/Drivers/CMSIS/Device/ST/STM32F4xx/Include -I$P/Drivers/CMSIS/Include -I$P/.. -I$REPO/fota"
    OBJS=""
    for f in $(find "$P/Core/Src" "$P/Drivers" "$REPO/fota" -name '*.c' | sort); do
        o=$OUT/$(echo "${f#$REPO/}" | tr '/.' '__').o
        case "$f" in
            "$REPO"/fota/*) W="-Wall -Wextra -Werror" ;;
            *) W="-Wall" ;;
        esac
        ${CROSS}gcc $CPU -std=gnu11 -g3 $OPT -ffunction-sections -fdata-sections $W \
            -DUSE_HAL_DRIVER -D$PART $EXTRA $INC --specs=nano.specs -c "$f" -o "$o"
        OBJS="$OBJS $o"
    done
    ${CROSS}gcc $CPU -g3 -x assembler-with-cpp -c "$P"/Core/Startup/*.s -o "$OUT/startup.o"
    NAME=$(basename "$P")
    ${CROSS}gcc $CPU -o "$OUT/$NAME.elf" $OBJS "$OUT/startup.o" -T"$(ls "$P"/*_FLASH.ld)" \
        --specs=nosys.specs --specs=nano.specs -Wl,-Map="$OUT/$NAME.map" -Wl,--gc-sections -static \
        -Wl,--start-group -lc -lm -Wl,--end-group
    ${CROSS}objcopy -O binary "$OUT/$NAME.elf" "$OUT/$NAME.bin"
    printf '%-12s ' "$NAME"
    ${CROSS}size "$OUT/$NAME.elf" | tail -1 | awk '{ printf "flash %6d  ram %6d\n", $1 + $2, $2 + $3 }'
    case "$NAME" in
        *_app) python3 "$REPO/tools/fota_pack.py" "$OUT/$NAME.bin" --config "$P/../fota_config.h" \
                   -o "$OUT/$NAME.fota" ;;
    esac
}

build f407-sim7600-w25q/f407_boot STM32F407xx -Os -DFOTA_BOOTLOADER
build f407-sim7600-w25q/f407_app  STM32F407xx -Os
build f411-w5500/f411_boot        STM32F411xE -Os -DFOTA_BOOTLOADER
build f411-w5500/f411_app         STM32F411xE -Os
