#!/bin/bash
# Look at a running board from the PC without resetting it, over the debug USB port.
#
#   tools/attach.sh [-k] [-l LOG] [COMMAND[@SECONDS]...]
#
# Types the commands into sh (the debug USB port is sh's input too) and prints
# what the board answers. With -k, types "kshell" first, runs the commands in
# kshell and leaves it with "exit", so the computer is not left frozen.
# With no commands: "ps" and "memwatch" (with -k: "ps" and "heap").
# Opening this port does not reset the board (checked 2026-12-21); the UART
# and "make monitor" may. Everything else is as in kshell-drive.sh.
#
# Example:  tools/attach.sh -k "tasks@2"
set -eu

dir=$(dirname "$0")
kshell=0
args=()
while [[ ${1-} == -k || ${1-} == -l ]]; do
    if [[ $1 == -k ]]; then
        kshell=1
        shift
    else
        [[ $# -ge 2 ]] || { echo "attach: -l needs a file" >&2; exit 2; }
        args=(-l "$2")
        shift 2
    fi
done
if [[ ${1-} == -h || ${1-} == --help ]]; then
    sed -n '2,13s/^# \{0,1\}//p' "$0" >&2
    exit 2
fi

if [[ $# -eq 0 ]]; then
    if (( kshell )); then set -- ps heap; else set -- ps memwatch; fi
fi
if (( kshell )); then
    exec "$dir/kshell-drive.sh" "${args[@]}" "kshell@2" "$@" "exit@2"
fi
exec "$dir/kshell-drive.sh" "${args[@]}" "$@"
