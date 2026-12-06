#!/bin/bash
# Drive the terminal (sh at boot; kshell once entered) from the host over the debug USB port (CONFIG_TTY_USB_INPUT)
# and show the terminal traffic from the TTY mirror. For tests on the board.
#
#   tools/kshell-drive.sh [-l LOG] COMMAND[@SECONDS]...
#
# Each COMMAND is typed followed by Enter, then the script waits SECONDS
# (default 1) before the next one. An empty COMMAND just presses Enter.
# A COMMAND ending in Ctrl-D ($'\x04') is sent without Enter.
# The full debug log goes to LOG (default: a temporary file, removed).
# Prints the mirror lines of the TTY (tty0) and of kshell's console
# ("con"), kshell's enter/leave lines and the proc log lines.
#
# Example:  tools/kshell-drive.sh "count 3@4" "ps"
set -eu

log=""
if [[ ${1-} == -l ]]; then
    log=$2
    shift 2
fi
if [[ $# -eq 0 ]]; then
    sed -n '2,13s/^# \{0,1\}//p' "$0" >&2
    exit 2
fi

port=$(ls -d /dev/serial/by-id/usb-Espressif_* 2>/dev/null | head -n 1)
if [[ -z $port ]]; then
    echo "kshell-drive: no Espressif USB port in /dev/serial/by-id" >&2
    exit 1
fi
if [[ -z $log ]]; then
    log=$(mktemp)
    trap 'rm -f "$log"' EXIT
fi

stty -F "$port" raw -echo
cat "$port" > "$log" &
reader=$!
sleep 1

for arg in "$@"; do
    command=${arg%@*}
    wait=1
    [[ $arg == *@* ]] && wait=${arg##*@}
    if [[ $command == *$'\x04' ]]; then
        printf '%s' "$command" > "$port"
    else
        printf '%s\r' "$command" > "$port"
    fi
    sleep "$wait"
done
sleep 1
kill "$reader" 2>/dev/null || true

# Drop the ANSI colors of ESP-IDF's log lines.
sed 's/\x1b\[[0-9;]*m//g' "$log" | grep -a -E 'tty[0-9] [<>]|con [<>]|kshell: (entered|left)|proc:' || true
