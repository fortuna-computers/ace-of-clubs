#!/usr/bin/env python3
"""Checks the inline examples of doc/ (DOCUMENTATION.md, "Examples").

Under a heading called "Example" or "Examples" (any level, until the next
heading of the same or a higher level), every fenced block whose info string
is exactly `c`, `lua` or `teal` must be a complete program: C blocks are built
with the SDK's make recipe (sdk/ace.mk), Lua blocks are parsed (not run) with a
host build of our Lua, Teal blocks are type-checked (not run) with the vendored
`tl` on the PC's Lua 5.5, with the Ace's `.d.tl` files on its path (as `make
teal-check` does; skipped when the PC has no Lua 5.5). Blocks marked
`c fragment` / `lua fragment` / `teal fragment`, `sh` and the like are skipped.
doc/developer/lua/teal/ (upstream's tutorial) is not scanned.

    check.py [--build DIR] [--doc DIR] [--self-test]
"""
import argparse, os, re, shutil, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
HEAD = re.compile(r"^(#+)\s+(.*?)\s*$")
FENCE = re.compile(r"^```(.*)$")


def extract(path):
    """Yields (line, kind, code) for each checked block of a page."""
    level = None   # level of the Example heading we are inside, or None
    lines = open(path, encoding="utf-8").read().split("\n")
    i = 0
    while i < len(lines):
        m = FENCE.match(lines[i])
        if m:                       # a block: find its end
            info, start = m.group(1).strip(), i
            i += 1
            body = []
            while i < len(lines) and not lines[i].startswith("```"):
                body.append(lines[i])
                i += 1
            if level is not None and info in ("c", "lua", "teal"):
                yield start + 1, info, "\n".join(body) + "\n"
        else:
            h = HEAD.match(lines[i])
            if h:
                n = len(h.group(1))
                if h.group(2).lower() in ("example", "examples"):
                    level = n
                elif level is not None and n <= level:
                    level = None
        i += 1


def pages(doc):
    for d, _, files in sorted(os.walk(doc)):
        if os.path.join("developer", "lua", "teal") in d:   # upstream's tutorial
            continue
        for f in sorted(files):
            if f.endswith(".md"):
                yield os.path.join(d, f)


def first_error(text):
    lines = [l.strip() for l in text.splitlines() if l.strip()]
    for key in ("error", "undefined", "not exported"):
        for l in lines:
            if key in l:
                return re.sub(r"^\S*/ex\.c:", "ex.c:", l)
    return lines[0] if lines else "failed"


def build_lua_checker(build):
    """Host build of our Lua plus a driver that only loads files."""
    exe = os.path.join(build, "luacheck")
    if os.path.exists(exe):
        return exe
    os.makedirs(build, exist_ok=True)
    drv = os.path.join(build, "drv.c")
    open(drv, "w").write(
        '#include "lua.h"\n#include "lauxlib.h"\n#include <stdio.h>\n'
        "int main(int c,char**v){lua_State*L=luaL_newstate();int bad=0;\n"
        "for(int i=1;i<c;i++) if(luaL_loadfile(L,v[i])!=LUA_OK){\n"
        'fprintf(stderr,"%s\\n",lua_tostring(L,-1));bad=1;lua_pop(L,1);}\n'
        "return bad;}\n")
    lua = os.path.join(ROOT, "programs", "sh", "lua")
    srcs = [os.path.join(lua, f) for f in sorted(os.listdir(lua))
            if f.endswith(".c") and f not in ("lua.c", "luac.c")]
    r = subprocess.run(["gcc", "-O0", "-w", "-I", lua, drv, *srcs, "-o", exe, "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        sys.exit("examples-test: cannot build the host Lua:\n" + r.stderr)
    return exe


def check_c(code, build, n):
    """Builds one C block with sdk/ace.mk; returns None or an error text."""
    work = os.path.join(build, "c%d" % n)
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    open(os.path.join(work, "ex.c"), "w").write(code)
    libs = ""
    if re.search(r'#\s*include\s*[<"]ui_term\.h[>"]', code):
        libs = "$(ACE_UI_TERM)"
        extra = "CFLAGS += -w\n"
    elif re.search(r'#\s*include\s*[<"]ui_view\.h[>"]', code):
        libs = "$(ACE_UI_VIEW)"
        extra = ""
    elif re.search(r'#\s*include\s*[<"]ui_code\.h[>"]', code):
        libs = "$(ACE_UI_CODE)"
        extra = ""
    elif re.search(r'#\s*include\s*[<"]ui\.h[>"]', code):
        libs = "$(ACE_UI)"
        extra = ""
    elif re.search(r'#\s*include\s*[<"]game\.h[>"]', code):
        libs = "$(ACE_GAME)"
        extra = ""
    elif re.search(r'#\s*include\s*[<"]wm_client\.h[>"]', code):
        libs = "$(ACE_WM_CLIENT)"
        extra = ""
    elif re.search(r'#\s*include\s*[<"]ftp\.h[>"]', code):
        libs = "$(ACE_FTP)"
        extra = ""
    elif re.search(r'#\s*include\s*[<"]rss\.h[>"]', code):
        libs = "$(ACE_RSS)"
        extra = ""
    elif re.search(r'#\s*include\s*[<"]service\.h[>"]', code):
        libs = "$(ACE_SERVICE)"
        extra = ""
    else:
        extra = ""
    open(os.path.join(work, "Makefile"), "w").write(
        "include %s/sdk/ace.mk\n%s\n"
        "build/ex: ex.c %s $(ACE_DEPS)\n\t$(ACE_LINK)\n" % (ROOT, extra, libs))
    r = subprocess.run(["make", "-s", "-C", work], capture_output=True, text=True)
    return None if r.returncode == 0 else first_error(r.stderr + r.stdout)


def check_lua(code, build, n, luacheck):
    f = os.path.join(build, "l%d.lua" % n)
    open(f, "w").write(code)
    r = subprocess.run([luacheck, f], capture_output=True, text=True)
    return None if r.returncode == 0 else r.stderr.strip().splitlines()[0]


def find_lua55():
    """The PC's Lua 5.5 (as test/teal/check.sh finds it), or None."""
    for c in (os.environ.get("LUA55"), os.path.expanduser("~/.local/lua55/bin/lua"),
              "lua5.5", "lua"):
        exe = c and shutil.which(c)
        if exe:
            out = subprocess.run([exe, "-v"], capture_output=True, text=True)
            if (out.stdout + out.stderr).startswith("Lua 5.5"):
                return exe
    return None


def check_teal(code, build, n, lua55):
    """Type-checks one Teal block with tl; returns None or an error text."""
    tl = os.path.join(build, "tl")
    if not os.path.exists(tl):      # the CLI as installed on the board
        sed = subprocess.run(["sed", "-f", os.path.join(ROOT, "programs", "teal-port", "tl.sed"),
                              os.path.join(ROOT, "programs", "teal", "tl")],
                             capture_output=True, text=True)
        open(tl, "w").write(sed.stdout)
    f = os.path.join(build, "t%d.tl" % n)
    open(f, "w").write(code)
    env = dict(os.environ, LUA_PATH="%s/programs/teal/?.lua;%s/programs/lualib-decl/?.lua;;"
               % (ROOT, ROOT))
    r = subprocess.run([lua55, tl, "check", "--global-env-def", "lua55", f],
                       capture_output=True, text=True, env=env)
    if r.returncode == 0:
        return None
    for l in (r.stdout + r.stderr).splitlines():     # the first error line
        m = re.match(r"^\S*/t\d+\.tl:(\d+:\d+: .*)$", l)
        if m and "warning" not in l and not re.search(r": (unused|variable .* never)", l):
            return m.group(1)
    return first_error(r.stdout + r.stderr)


def run(doc, build, have_c, quiet=False):
    luacheck = build_lua_checker(build)
    lua55 = find_lua55()
    nc = nl = nt = 0
    fails = []
    n = 0
    for page in pages(doc):
        for line, kind, code in extract(page):
            n += 1
            rel = os.path.relpath(page, ROOT) if page.startswith(ROOT) else page
            if kind == "teal":
                if not lua55:
                    continue
                nt += 1
                err = check_teal(code, build, n, lua55)
            elif kind == "c":
                if not have_c:
                    continue
                nc += 1
                err = check_c(code, build, n)
            else:
                nl += 1
                err = check_lua(code, build, n, luacheck)
            if err:
                fails.append("%s:%d: %s: %s" % (rel, line, kind, err))
    for f in fails:
        if not quiet:
            print(f)
    if not quiet:
        print("examples-test: %d C, %d Lua, %d Teal checked, %d failed"
              % (nc, nl, nt, len(fails)))
        if not lua55:
            print("examples-test: no Lua 5.5 on the PC: Teal blocks skipped (set LUA55)")
    return nc, nl, nt, fails


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--doc", default=os.path.join(ROOT, "doc"))
    ap.add_argument("--build", default=os.path.join(ROOT, "kernel", "build", "host", "examples"))
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    have_c = shutil.which("xtensa-esp32s3-elf-gcc") is not None
    if not have_c:
        print("examples-test: no ESP-IDF toolchain (source load-esp32.sh): C blocks skipped")
    if a.self_test:
        # fixtures: a good and a bad block each of C, Lua and Teal; fragments skipped
        fx = os.path.join(ROOT, "test", "examples", "fixtures")
        with tempfile.TemporaryDirectory() as tmp:
            nc, nl, nt, fails = run(fx, tmp, have_c, quiet=True)
        have_t = find_lua55() is not None
        want_c = 2 if have_c else 0
        want_t = 2 if have_t else 0
        want_fail = 1 + (1 if have_c else 0) + (1 if have_t else 0)
        ok = (nc, nl, nt, len(fails)) == (want_c, 2, want_t, want_fail)
        if ok:
            print("examples-test self-test: ok")
            return 0
        print("examples-test self-test: FAILED (got %d C, %d Lua, %d Teal, %d failed; "
              "want %d, 2, %d, %d)" % (nc, nl, nt, len(fails), want_c, want_t, want_fail))
        return 1
    _, _, _, fails = run(a.doc, a.build, have_c)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
