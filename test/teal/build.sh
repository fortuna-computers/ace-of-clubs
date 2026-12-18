#!/bin/sh
# Host test of programs/teal-port/tl_build.lua (task 5.4k): builds a throwaway project
# with each Lua 5.5 the PC has (the helper's `ls`/`stat` fallback stands in for posix.so).
# Called by check.sh (make teal-check).
here=$(cd "$(dirname "$0")" && pwd)
root=$here/../..
export LUA_PATH="$root/programs/teal/?.lua;$root/programs/lualib-decl/?.lua;./?.lua;./?.tl;;"
lua=
for c in "$LUA55" "$HOME/.local/lua55/bin/lua" lua5.5 lua; do
    [ -n "$c" ] && command -v "$c" >/dev/null 2>&1 || continue
    case $("$c" -v 2>&1) in "Lua 5.5"*) lua=$c; break;; esac
done
[ -n "$lua" ] || { echo "build: skipped (no Lua 5.5)"; exit 0; }
helper=$root/programs/teal-port/tl_build.lua
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
cd "$work" || exit 1
fail() { echo "build: $*"; exit 1; }
run() { out=$("$lua" "$helper" "$@" 2>err.txt); code=$?; }

mkdir lib .hidden
printf 'local u = require("lib.util")\nprint(u.twice(21))\n' > main.tl
printf 'return { twice = function(n: integer): integer return n * 2 end }\n' > lib/util.tl
printf 'global type Foo = integer\n' > decl.d.tl
printf 'local x: integer = "no"\n' > .hidden/skip.tl

run
[ $code = 0 ] || fail "first run exit $code: $(cat err.txt)"
[ "$(echo "$out" | sort)" = "Wrote: .compiled/lib/util.lua
Wrote: .compiled/main.lua" ] || fail "first run output: $out"
[ "$(cat .compiled/.gitignore)" = "*" ] || fail "no .compiled/.gitignore"
[ ! -e .compiled/decl.lua ] && [ ! -e .compiled/.hidden ] || fail ".d.tl or dot-folder built"
[ "$(LUA_PATH='./.compiled/?.lua;;' $lua .compiled/main.lua)" = 42 ] || fail "built main.lua does not run"

run
[ $code = 0 ] && [ -z "$out" ] && [ ! -s err.txt ] || fail "second run should print nothing: $out"

# Only the touched file is rebuilt; equal mtimes are fresh.
touch -d '2030-01-01' main.tl; touch -d '2029-01-01' .compiled/main.lua
run
[ "$out" = "Wrote: .compiled/main.lua" ] || fail "touched main.tl: $out"
touch -d '2030-01-01' main.tl .compiled/main.lua
run
[ -z "$out" ] || fail "equal mtimes rebuilt: $out"

run --all; touch -d 2020-01-01 main.tl
[ "$(echo "$out" | wc -l)" = 2 ] || fail "--all: $out"

# A type error: exit 1, file:L:C: line, nothing written for it, the others still built.
printf 'local x: integer = "no"\n' > lib/bad.tl
printf 'return 1\n' > ok2.tl
run
[ $code = 1 ] || fail "type error: exit $code"
grep -q '^lib/bad.tl:1:[0-9]*: ' err.txt || fail "no lib/bad.tl:L:C line: $(cat err.txt)"
[ ! -e .compiled/lib/bad.lua ] || fail "bad.lua written"
[ "$out" = "Wrote: .compiled/ok2.lua" ] || fail "other file not built: $out"

# --out: an absolute folder whose parents are missing; nothing goes to .compiled/.
rm -f lib/bad.tl ok2.tl; rm -rf .compiled
o=$work/abs/out/dir
run --out "$o"
[ $code = 0 ] || fail "--out exit $code: $(cat err.txt)"
[ "$(echo "$out" | sort)" = "Wrote: $o/lib/util.lua
Wrote: $o/main.lua" ] || fail "--out output: $out"
[ "$(cat "$o/.gitignore")" = "*" ] || fail "no .gitignore in the --out folder"
[ ! -e .compiled ] || fail "--out created .compiled/"
[ "$(LUA_PATH="$o/?.lua;;" $lua "$o/main.lua")" = 42 ] || fail "--out main.lua does not run"
run --out "$o"
[ $code = 0 ] && [ -z "$out" ] || fail "--out second run should print nothing: $out"
run --all --out "$o"; [ "$(echo "$out" | wc -l)" = 2 ] || fail "--all --out: $out"
run --out "$o" --all; [ "$(echo "$out" | wc -l)" = 2 ] || fail "--out --all: $out"
run --bogus; [ $code = 2 ] || fail "bad option: exit $code"

# No .tl files.
mkdir empty && cd empty || exit 1
run
[ $code = 0 ] && [ "$out" = "No Teal files." ] || fail "no files: $code $out"
cd ..
echo "build: tl_build.lua behaves on the PC's Lua 5.5"
