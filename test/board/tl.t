# tl: the Teal compiler (5.4a2): /sys/sh/tl on /sys/lualib/tl.lua.
# sh has no 2> redirection: errors (stderr) show on the terminal, the banner (stdout) goes to /dev/null.
% timeout 120

$ tl --version
0.24.8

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
