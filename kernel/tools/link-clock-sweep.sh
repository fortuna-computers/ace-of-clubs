#!/bin/bash
# Sweep the graphics card link's SPI clock (task 16.5a): for each clock, set it
# (kshell `gpu clock`, through run.py --gpu-clock), run `gputest speed` three
# times and a few graphics test files, and print a table.
#
#   kernel/tools/link-clock-sweep.sh [KHZ...]      (default: 1200 2000 4000 8000 16000)
#
# Needs the board (take .claude/TEST.lock first). Turn Wi-Fi off in the card's
# settings beforehand if the debug link garbles (`config set wifi.enabled no`);
# test mode ignores the card's settings anyway, so the battery runs without it.
set -u
here=$(cd "$(dirname "$0")/.." && pwd)
clocks=("$@")
[[ ${#clocks[@]} -eq 0 ]] && clocks=(1200 2000 4000 8000 16000)
files=${SWEEP_FILES:-gfx gpu wm term imgview mdview}
out=$(mktemp -d)
trap 'make -C "$here" board-test-off >/dev/null 2>&1' INT TERM

printf '%-7s | %-44s | %-26s | %s\n' kHz "gputest speed (x3)" "battery" "link errors in logs"
for k in "${clocks[@]}"; do
    speeds=""
    for i in 1 2 3; do
        r=$(cd "$here" && python3 ../test/board/run.py --gpu-clock "$k" --cmd "/sys/tests/gputest speed" 2>&1 \
            | grep -E "gputest speed|\[exit" | tr '\n' ' ')
        speeds+="$(echo "$r" | sed -E 's/gputest speed: [0-9]+ bytes in ([0-9.]+) s, ([0-9]+) KB\/s.*echo ([a-z]+).*/\2KB\/s \3/;s/\[exit [0-9]+\]//') | "
    done
    t0=$SECONDS
    log=$out/battery-$k.log
    (cd "$here" && python3 ../test/board/run.py --gpu-clock "$k" $files) >"$log" 2>&1
    wall=$((SECONDS - t0))
    summary=$(grep -E "^[0-9]+ passed" "$log" | sed -E 's/ \(graphics.*//')
    errs=$(cat "$log" "$here"/../test/board/out/debug.log 2>/dev/null | grep -ciE "out of step|resync|garbled")
    printf '%-7s | %-44s | %-26s | %s\n' "$k" "$speeds" "${summary:-no summary} ${wall}s" "$errs"
done
echo "logs: $out"
