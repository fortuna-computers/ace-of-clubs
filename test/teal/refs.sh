#!/bin/sh
# Host test of programs/teal-port/tl_refs.lua (task 5.4g1): runs the helper on the
# fixture project test/teal/refs/ with each Lua the PC has (5.1 and 5.5) and diffs the
# output with refs/<file>.expected. Called by check.sh (make teal-check).
here=$(cd "$(dirname "$0")" && pwd)
root=$here/../..
# check.sh passes tl.lua as installed (5.4l): TEAL_LIB with the stdlib snapshot (Lua
# 5.5 bytecode), TEAL_LIB_PLAIN without it, for the other Lua versions.
lib55=${TEAL_LIB:-$root/programs/teal}
lib=${TEAL_LIB_PLAIN:-$root/programs/teal}
n=0
for c in "$LUA55" "$HOME/.local/lua55/bin/lua" lua5.1 lua; do
    [ -n "$c" ] && command -v "$c" >/dev/null 2>&1 || continue
    case " $seen " in *" $("$c" -v 2>&1 | cut -d' ' -f2) "*) continue;; esac
    seen="$seen $("$c" -v 2>&1 | cut -d' ' -f2)"
    case $("$c" -v 2>&1) in "Lua 5.5"*) l=$lib55;; *) l=$lib;; esac
    export LUA_PATH="$l/?.lua;$root/programs/lualib-decl/?.lua;./?.lua;./?.tl;;"
    for exp in "$here"/refs/*.expected; do
        f=$(basename "$exp" .expected)
        got=$(cd "$here/refs" && "$c" "$root/programs/teal-port/tl_refs.lua" "$f" 2>&1)
        if [ "$got" != "$(cat "$exp")" ]; then
            echo "refs: $f differs under $("$c" -v 2>&1 | cut -d' ' -f1-2):"
            echo "$got" | diff "$exp" - | head -20
            exit 1
        fi
        n=$((n + 1))
    done
done
# A missing file fails with a reason (exit 1).
c=$(command -v lua5.1 || command -v lua)
export LUA_PATH="$lib/?.lua;$root/programs/lualib-decl/?.lua;./?.lua;./?.tl;;"
if (cd "$here/refs" && "$c" "$root/programs/teal-port/tl_refs.lua" nosuch.tl >/dev/null 2>&1); then
    echo "refs: a missing file should exit 1"; exit 1
fi
echo "refs: $n helper run(s) match their .expected"
