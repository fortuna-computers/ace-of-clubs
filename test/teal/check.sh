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
# tl.lua as installed on the board, patched by tl_lua.sed (5.4l), in three folders:
# plain (no snapshot), snap (with the stdlib snapshot), old (a snapshot whose
# version is wrong, which must be refused). The checks run with snap and plain and
# must print the same text.
luac=
for c in "$LUAC55" "$(dirname "$(command -v "$lua")")/luac" luac5.5 luac; do
    [ -n "$c" ] && command -v "$c" >/dev/null 2>&1 || continue
    case $("$c" -v 2>&1) in "Lua 5.5"*) luac=$c; break;; esac
done
[ -n "$luac" ] || { echo "teal-check: FAILED: no Lua 5.5 luac next to $lua (set LUAC55)"; exit 1; }
for d in plain snap old; do
    mkdir -p "$work/$d" || exit 1
    sed -f "$root/programs/teal-port/tl_lua.sed" "$root/programs/teal/tl.lua" > "$work/$d/tl.lua" || exit 1
    cp "$root/programs/teal/argparse.lua" "$work/$d/"
done
LUA_PATH="$work/plain/?.lua;;" "$lua" "$root/programs/teal-port/tl_snapshot.lua" > "$work/tl_stdlib.lua" 2>"$work/snapshot.log" \
    || { cat "$work/snapshot.log"; echo "teal-check: FAILED: tl_snapshot.lua"; exit 1; }
"$luac" -s -o "$work/snap/tl_stdlib.luac" "$work/tl_stdlib.lua" || exit 1
sed 's/^return { version = "[^"]*"/return { version = "0"/' "$work/tl_stdlib.lua" > "$work/old.lua"
"$luac" -s -o "$work/old/tl_stdlib.luac" "$work/old.lua" || exit 1
# lua55.d.tl is the global environment, as on the board (tl.sed).
# tl finds a module's declarations (?.d.tl) through package.path, as on the board.
files="$here/ok.tl $(find "$root"/programs/lualib-decl -name '*.d.tl' | sort) $(ls "$here"/use_*.tl 2>/dev/null) $root/programs/demos/catchtl/main.tl $root/programs/tests/gamequittl/main.tl"
# check DIR: checks every file with tl.lua from $work/DIR; the output goes to $work/DIR.out.
check() {
    export LUA_PATH="$work/$1/?.lua;$root/programs/lualib-decl/?.lua;;"
    n=0
    : > "$work/$1.out"
    for f in $files; do
        out=$("$lua" "$work/tl" check --global-env-def lua55 "$f" 2>&1) || { echo "$out"; echo "teal-check: FAILED on $f ($1)"; exit 1; }
        echo "$out" >> "$work/$1.out"
        n=$((n + 1))
    done
    # Each bad_*.tl holds a deliberate type error and must fail (else the declarations are "any").
    for f in "$here"/bad_*.tl; do
        [ -f "$f" ] || continue
        if out=$("$lua" "$work/tl" check --global-env-def lua55 "$f" 2>&1); then
            echo "teal-check: $f should FAIL to type-check but passed ($1)"; exit 1
        fi
        echo "$out" >> "$work/$1.out"
        n=$((n + 1))
    done
}
check snap
check plain
if ! cmp -s "$work/snap.out" "$work/plain.out"; then
    echo "teal-check: FAILED: output differs with and without the stdlib snapshot:"
    diff "$work/plain.out" "$work/snap.out" | head -20
    exit 1
fi
out=$(LUA_PATH="$work/old/?.lua;$root/programs/lualib-decl/?.lua;;" "$lua" "$work/tl" check --global-env-def lua55 "$here/ok.tl" 2>&1) \
    || { echo "$out"; echo "teal-check: FAILED: tl with a stale snapshot"; exit 1; }
case $out in *"tl: stdlib snapshot not used: made by tl 0,"*) ;; *)
    echo "$out"; echo "teal-check: FAILED: a stale snapshot was not refused"; exit 1;; esac
echo "teal-check: $n file(s) type-check with tl $("$lua" "$work/tl" --version) on $("$lua" -v | cut -d' ' -f1-2), the same with the stdlib snapshot"
TEAL_LIB="$work/snap" TEAL_LIB_PLAIN="$work/plain" "$here/refs.sh" || exit 1
"$here/build.sh" || exit 1
