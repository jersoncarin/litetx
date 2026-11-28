#!/usr/bin/env bash
# LiteTX test runner: builds the core + test HAL once, runs every test in parallel and prints
# one PASSED / FAILED line per test. Full output of each test goes to build/tests/<name>.log.
#
#   tests/run.sh               run everything
#   tests/run.sh core msp      run only the named tests
#   tests/run.sh -v core       also print the full log of each test
#   tests/run.sh -l            list the tests
#
# Needs Linux / WSL gcc (ASan + UBSan are used when available). On Windows: tests\run.ps1
cd "$(dirname "$0")/.." || exit 2

# name | description
TESTS=(
  "build|core + test HAL compile with -Wall -Wextra, 0 warnings"
  "arm|core + N32G435 target compile + link for Cortex-M4F, 0 warnings"
  "system|power on/off, HID/VCP boot, switches, mixer, trims, ELRS discovery, MSP, DFU"
  "core|storage, power state machine, buttons, calibration, mixer, LEDs, RF on/off"
  "msp|MSP v1/v2 parser and commands: framing, resync, validation, reboot/DFU"
  "rc_sync|RC frame scheduler + CRSF 0x3A sync, 50-1000 Hz, jitter, timeouts"
  "passthrough|ELRS passthrough auto-baud (esptool CHANGE_BAUDRATE), 921600 restore"
  "fuzz|MSP + CRSF mutational fuzz (200k iterations), parser recovery"
)

VERBOSE=0; PICK=()
for a in "$@"; do
  case "$a" in
    -v) VERBOSE=1 ;;
    -l) for t in "${TESTS[@]}"; do printf '  %-12s %s\n' "${t%%|*}" "${t#*|}"; done; exit 0 ;;
    *)  PICK+=("$a") ;;
  esac
done
want() { [ ${#PICK[@]} -eq 0 ] && return 0; for p in "${PICK[@]}"; do [ "$p" = "$1" ] && return 0; done; return 1; }

OUT=build/tests; rm -rf "$OUT/obj" "$OUT"/*.log "$OUT"/*.status; mkdir -p "$OUT/obj"
INC="-Isrc/core/include -Itests"
BASE="-std=gnu99 -O1 -g -Wall -Wextra $INC"
SAN=""
if echo 'int main(void){return 0;}' | gcc -fsanitize=address,undefined -x c - -o "$OUT/.san" >/dev/null 2>&1; then
  SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
fi
export ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1

result() { # name status count
  echo "$2 $3" > "$OUT/$1.status"
}

# build checks
if want build; then
  ( : > "$OUT/build.log"
    for f in src/core/*/*.c tests/test_hal.c; do
      gcc -std=c99 -Wall -Wextra $INC -c "$f" -o /dev/null >> "$OUT/build.log" 2>&1
    done
    n=$(grep -c 'warning:\|error:' "$OUT/build.log")
    [ "$n" -eq 0 ] && result build PASSED "" || result build FAILED "$n warn/err"
  ) &
fi
if want arm; then
  ( ARMGCC=""
    for c in arm-none-eabi-gcc tools/xpack-arm-none-eabi-gcc-*/bin/arm-none-eabi-gcc; do
      if [ -x "$c" ] || command -v "$c" >/dev/null 2>&1; then ARMGCC="$c"; break; fi
    done
    if [ -z "$ARMGCC" ]; then echo "arm-none-eabi-gcc not found" > "$OUT/arm.log"; result arm SKIPPED ""; exit; fi
    : > "$OUT/arm.log"
    SDK="src/targets/t8l_n32g435/sdk"
    ARM_INC="-Isrc/core/include -Isrc/targets/t8l_n32g435 -I$SDK/CMSIS/core -I$SDK/CMSIS/device -I$SDK/std_periph/inc -I$SDK/usbfs/inc"
    ARM_MCU="-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 -ffunction-sections -fdata-sections -DN32G43X -DUSE_STDPERIPH_DRIVER"
    for f in src/core/*/*.c src/targets/t8l_n32g435/*.c; do
      "$ARMGCC" -c $ARM_MCU -std=c99 -Os -Wall -Wextra $ARM_INC "$f" -o "$OUT/obj/arm_$(basename "$f").o" >> "$OUT/arm.log" 2>&1
    done
    for f in "$SDK"/std_periph/src/*.c "$SDK"/usbfs/src/*.c; do
      "$ARMGCC" -c $ARM_MCU -std=gnu99 -Os -w $ARM_INC "$f" -o "$OUT/obj/arm_$(basename "$f").o" >> "$OUT/arm.log" 2>&1
    done
    # link with the app linker script (0x08006000) so startup + memory layout stay valid
    "$ARMGCC" -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 "$OUT"/obj/arm_*.o \
      -T src/targets/t8l_n32g435/n32g435_app.ld -Wl,--gc-sections -Wl,--no-warn-rwx-segments \
      -nostartfiles --specs=nano.specs -o "$OUT/arm_t8l.elf" >> "$OUT/arm.log" 2>&1 || echo "error: link failed" >> "$OUT/arm.log"
    n=$(grep -c 'warning:\|error:' "$OUT/arm.log")
    [ "$n" -eq 0 ] && result arm PASSED "" || result arm FAILED "$n warn/err"
  ) &
fi

# shared objects for the C tests (built once, in parallel)
NEED=0; for t in system core msp rc_sync passthrough fuzz; do want $t && NEED=1; done
if [ $NEED -eq 1 ]; then
  ls src/core/*/*.c tests/test_hal.c | \
    xargs -P 8 -I{} sh -c 'gcc '"$BASE $SAN"' -c "{}" -o "'"$OUT"'/obj/$(basename "{}" .c).o" 2>>"'"$OUT"'/obj/build_err.log"'
  OBJS=$(ls "$OUT"/obj/*.o | grep -v '/arm_')
fi

run_test() { # name [args...]
  local n=$1; shift; local log="$OUT/$n.log"
  if ! gcc $BASE $SAN "tests/test_$n.c" $OBJS -o "$OUT/test_$n" > "$log" 2>&1; then result "$n" FAILED "build error"; return; fi
  ( cd "$OUT" && timeout 600 "./test_$n" "$@" ) >> "$log" 2>&1
  local rc=$? line p f
  line=$(grep -E '^RESULT: ' "$log" | tail -1)
  p=$(echo "$line" | sed -nE 's/^RESULT: ([0-9]+) pass.*/\1/p'); f=$(echo "$line" | sed -nE 's/.* ([0-9]+) fail.*/\1/p')
  if [ $rc -eq 0 ] && [ -n "$p" ] && [ "${f:-1}" -eq 0 ]; then result "$n" PASSED "$p/$p"
  elif [ $rc -eq 124 ]; then result "$n" FAILED "timeout"
  elif [ -n "$p" ]; then result "$n" FAILED "$p/$((p + f))"
  else result "$n" FAILED "exit $rc"; fi
}
for t in system core msp rc_sync passthrough; do want $t && run_test $t & done
want fuzz && run_test fuzz 1 200000 &
wait

# report
total=0; bad=0
for t in "${TESTS[@]}"; do
  n=${t%%|*}; d=${t#*|}; want "$n" || continue
  read -r st cnt < "$OUT/$n.status" 2>/dev/null || { st=FAILED; cnt="no result"; }
  total=$((total + 1))
  printf '%-7s %-12s %-9s %s\n' "$st" "$n" "$cnt" "$d"
  if [ "$st" = FAILED ]; then
    bad=$((bad + 1))
    grep -E '^ *FAIL|Assertion|runtime error|ERROR:|\*\*\* HANG|error:|warning:|Aborted' "$OUT/$n.log" | head -8 | sed 's/^/          /'
  fi
  [ $VERBOSE -eq 1 ] && sed 's/^/    | /' "$OUT/$n.log"
done
[ -z "$SAN" ] && echo "note: sanitizers unavailable, built without ASan/UBSan"
echo "$((total - bad))/$total passed  (logs: $OUT/<name>.log)"
[ $bad -eq 0 ]
