# tl: the Teal compiler (5.4a2): /sys/sh/tl on /sys/lualib/tl.lua.
# sh has no 2> redirection: errors (stderr) show on the terminal, the banner (stdout) goes to /dev/null.
% timeout 120

$ tl --version
0.24.8

# --- the standard library snapshot (5.4l): in the ROM, made by this tl
$ ls /sys/lualib/tl_stdlib.luac
/sys/lualib/tl_stdlib.luac
$ lua -e 'print(dofile("/sys/lualib/tl_stdlib.luac").version, require("tl").version())'
0.24.8	0.24.8

# --- check: a good file, a bad one (errors go to stderr as file:L:C: msg)
$ printf 'local function twice(n: number): number\n   return n * 2\nend\nprint(twice(21))\n' > good.tl; tl check good.tl; echo $?
...
~ Type checked good\.tl
...
0
$ printf 'local a: number = 1\nlocal b: number = 2\nlocal c: number = "x"\nprint(a, b, c)\n' > x.tl; tl check x.tl > /dev/null; echo $?
...
~ x\.tl:3:.*
...
1

# --- gen: writes g.lua beside the source, which lua runs
$ printf 'local s: string = "from teal"\nprint(s, ...)\n' > g.tl; tl gen g.tl > /dev/null; echo $?; lua g.lua a b
0
from teal	a	b
$ tl gen good.tl g.tl > /dev/null; echo $?; ls good.lua g.lua
0
g.lua
good.lua
$ printf 'local = 1\n' > syn.tl; tl gen syn.tl > /dev/null; echo $?
...
1

# --- run: arguments and the program's exit status
$ printf 'print(#arg, arg[1], arg[2])\nos.exit(7)\n' > r.tl; tl run r.tl one two; echo $?
2	one	two
7
$ tl run x.tl > /dev/null; echo $?
...
1

# --- a second .tl module from the same folder
$ printf 'local record M\n   n: number\nend\nlocal m: M = { n = 42 }\nreturn m\n' > mod2.tl
$ printf 'local m = require("mod2")\nprint("n", m.n)\n' > main2.tl; tl run main2.tl
n	42

# --- a missing file
$ tl check nosuch.tl > /dev/null; echo $?
...
1

# --- the declarations of the Lua libraries are found through package.path (5.4b1)
$ ls /sys/lualib/posix.d.tl /sys/lualib/ace.d.tl /sys/lualib/game.d.tl
/sys/lualib/ace.d.tl
/sys/lualib/game.d.tl
/sys/lualib/posix.d.tl
$ printf 'local posix = require("posix")\nlocal ace = require("ace")\nprint(posix.getpid(), #ace.ps())\nlocal r, w = posix.pipe()\nprint(r:fileno(), w:fileno())\n' > dec.tl; tl check dec.tl
...
~ Type checked dec\.tl
...
$ printf 'local ace = require("ace")\nace.audio_set_volume("loud")\n' > decbad.tl; tl check decbad.tl > /dev/null; echo $?
...
~ decbad\.tl:2:.*
...
1

# --- declarations of ui, socket, ssl and Lua 5.5's warn (5.4b2)
$ ls /sys/lualib/ui.d.tl /sys/lualib/socket.d.tl /sys/lualib/socket/http.d.tl /sys/lualib/ssl/https.d.tl /sys/lualib/lua55.d.tl
/sys/lualib/lua55.d.tl
/sys/lualib/socket.d.tl
/sys/lualib/socket/http.d.tl
/sys/lualib/ssl/https.d.tl
/sys/lualib/ui.d.tl
$ printf 'local ui = require("ui")\nlocal socket = require("socket")\nlocal win = ui.window{ title = "t", w = 50, h = 50 }\nwin:button{ x = 1, y = 1, w = 10, h = 10, text = "b", onclick = function(b: ui.Button) print(b.text) end }\nlocal tcp = assert(socket.tcp())\ntcp:settimeout(1)\nwarn("@off")\nprint(tcp:receive("*l"))\n' > uisock.tl; tl check uisock.tl
...
~ Type checked uisock\.tl
...
$ printf 'local ui = require("ui")\nlocal win = ui.window{ title = "t", w = 50, h = 50 }\nlocal n: integer = win.title\n' > uibad.tl; tl check uibad.tl > /dev/null; echo $?
...
1
$ printf 'warn(1)\n' > warnbad.tl; tl check warnbad.tl > /dev/null; echo $?
...
1

# --- the IDE's go-to-definition helper (5.4g1): a two-file project, one reference checked
$ printf 'local record R\n   n: number\nend\nfunction R:get(): number\n   return self.n\nend\nreturn R\n' > rmod.tl
$ printf 'local R = require("rmod")\nlocal r: R = { n = 1 }\nprint(r:get())\n' > rmain.tl
$ lua /sys/lualib/tl_refs.lua rmain.tl > refs.out; echo $?; grep '^3:9:3 ' refs.out
...
0
3:9:3 rmod.tl:4:12
$ lua /sys/lualib/tl_refs.lua nosuch.tl > /dev/null; echo $?
...
1

# --- the IDE's Play build (5.4k): changed .tl files to .compiled/, nothing when unchanged
$ mkdir bproj; cd bproj; mkdir lib
$ printf 'local u = require("lib.util")\nprint("twice", u.twice(21))\n' > main.tl
$ printf 'return { twice = function(n: integer): integer return n * 2 end }\n' > lib/util.tl
$ lua /sys/lualib/tl_build.lua > b1.out; echo $?; sort b1.out
0
Wrote: .compiled/lib/util.lua
Wrote: .compiled/main.lua
$ cat .compiled/.gitignore
*
$ lua /sys/lualib/tl_build.lua; echo $?
0
$ lua -e "package.path = './.compiled/?.lua;' .. package.path" .compiled/main.lua
twice	42
$ printf 'local n: integer = "x"\n' > lib/bad.tl; lua /sys/lualib/tl_build.lua > /dev/null; echo $?
...
~ lib/bad\.tl:1:.*
...
1
$ ls .compiled/lib
util.lua
$ rm lib/bad.tl
$ lua /sys/lualib/tl_build.lua --out /tmp/tlb --all | sort
Wrote: /tmp/tlb/lib/util.lua
Wrote: /tmp/tlb/main.lua
$ lua -e "package.path = '/tmp/tlb/?.lua;' .. package.path" /tmp/tlb/main.lua
twice	42
$ rm -r /tmp/tlb
$ cd ..
