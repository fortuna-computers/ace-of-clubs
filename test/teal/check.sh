#!/bin/sh
# make teal-check: type-check the Teal declarations (programs/lualib-decl/*.d.tl)
# and the fixture test/teal/ok.tl with the vendored compiler on the PC's Lua 5.5.
# Needs no ESP-IDF. Skipped (exit 0, says so) when the PC has no Lua 5.5.
here=$(cd "$(dirname "$0")" && pwd)
root=$here/../..
lua=
for c in "$LUA55" "$HOME/.local/lua55/bin/lua" lua5.5 lua; do
    [ -n "$c" ] && command -v "$c" >/dev/null 2>&1 || continue
    case $("$c" -v 2>&1) in "Lua 5.5"*) lua=$c; break;; esac
done
if [ -z "$lua" ]; then
    echo "teal-check: skipped (no Lua 5.5 on the PC; set LUA55 or build it into ~/.local/lua55)"
    exit 0
fi
work=${TEAL_CHECK_DIR:-$root/kernel/build/teal-check}   # build/ is not committed
mkdir -p "$work" || exit 1
# The CLI as installed on the board (shebang and Lua 5.5 fixes from tl.sed).
sed -f "$root/programs/teal-port/tl.sed" "$root/programs/teal/tl" > "$work/tl"
# lua55.d.tl is the global environment, as on the board (tl.sed).
# tl finds a module's declarations (?.d.tl) through package.path, as on the board.
export LUA_PATH="$root/programs/teal/?.lua;$root/programs/lualib-decl/?.lua;;"
files="$here/ok.tl $(find "$root"/programs/lualib-decl -name '*.d.tl' | sort) $(ls "$here"/use_*.tl 2>/dev/null) $root/programs/tests/catchtl/main.tl $root/programs/tests/gamequittl/main.tl"
n=0
for f in $files; do
    out=$("$lua" "$work/tl" check --global-env-def lua55 "$f" 2>&1) || { echo "$out"; echo "teal-check: FAILED on $f"; exit 1; }
    n=$((n + 1))
done
# Each bad_*.tl holds a deliberate type error and must fail (else the declarations are "any").
for f in "$here"/bad_*.tl; do
    [ -f "$f" ] || continue
    if "$lua" "$work/tl" check --global-env-def lua55 "$f" >/dev/null 2>&1; then
        echo "teal-check: $f should FAIL to type-check but passed"; exit 1
    fi
    n=$((n + 1))
done
echo "teal-check: $n file(s) type-check with tl $("$lua" "$work/tl" --version) on $("$lua" -v | cut -d' ' -f1-2)"
"$here/refs.sh" || exit 1
"$here/build.sh" || exit 1
