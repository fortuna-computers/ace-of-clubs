# Settings (task 7.1): /sys/etc and /sd/etc, the `config` command, Lua's
# ace.config_*. Tests use the [bt] section only; the card's own
# /sd/etc/system.conf is saved first and put back at the end. A [bt] section
# left there by a run that stopped halfway is dropped first.

$ lua -e 'local f = io.open("/sd/etc/system.conf") if not f then print("none") return end local keep, bt = {}, false for l in f:lines() do if l:match("^%[") then bt = l == "[bt]" end if not bt then keep[#keep + 1] = l .. "\n" end end f:close() local s = table.concat(keep) for _, p in ipairs({"/sd/tmp/bt/saved.conf", "/sd/etc/system.conf"}) do io.open(p, "w"):write(s):close() end print("saved")'
~ saved|none

# --- the built-in layer
$ head -n 1 /sys/etc/system.conf
\# /sys/etc/system.conf: the built-in settings, part of the firmware.
$ config get bt.none
? 1

# --- set, get, list, replace, unset
$ config set bt.name 'two words # and ;'
$ config get bt.name
two words # and ;
$ config | grep 'bt\.'
sd  bt.name = two words # and ;
$ config set bt.other 1; config set bt.name x; config | grep 'bt\.'
sd  bt.name = x
sd  bt.other = 1
$ grep -c '^\[bt\]' /sd/etc/system.conf
1
$ config set bt.other 1
$ config unset bt.name; config get bt.name
? 1
$ config unset bt.name
$ config unset bt.other; config | grep 'bt\.'
? 1

# --- bad names and values
$ config set bt.x ' lead'
config: set bt.x: Invalid argument
? 1
$ config set 'a b.c' 1
config: set a b.c: Invalid argument
? 1
$ config set nodot 1
config: nodot: not section.key
? 2
$ config get
usage: config
       config get section.key
       config set section.key value
       config unset section.key
? 2

# --- a file edited by hand: comments and bad lines are kept
$ echo '[bt]' >> /sd/etc/system.conf; echo '# mine' >> /sd/etc/system.conf; echo 'broken line' >> /sd/etc/system.conf; echo 'pass = a#b;c' >> /sd/etc/system.conf
$ config get bt.pass
a#b;c
$ config set bt.pass new; config get bt.pass; grep -c -e 'broken line' -e '# mine' /sd/etc/system.conf
new
2
$ config unset bt.pass

# --- Lua
$ lua -e 'local a = require("ace") print(a.config_set("bt", "lua", "v"), a.config_get("bt", "lua"), a.config_get("bt", "nope"), a.config_get("bt", "nope", "dflt"), a.config_has("bt", "lua"), a.config_has("bt", "nope"))'
~ true\s+v\s+nil\s+dflt\s+true\s+false
$ lua -e 'local a = require("ace") for _, e in ipairs(a.config_entries()) do if e.section == "bt" then print(e.key, e.value, e.from_sd) end end'
~ lua\s+v\s+true
$ lua -e 'local a = require("ace") print(a.config_unset("bt", "lua"), a.config_get("bt", "lua"))'
~ true\s+nil
$ lua -e 'print(require("ace").config_set("bt", "x", "two\nlines"))'
~ nil\s+config_set: Invalid argument\s+22

# --- put the card's own file back
$ lua -e 'local f = io.open("/sd/tmp/bt/saved.conf") if f then io.open("/sd/etc/system.conf", "w"):write(f:read("a")):close() f:close() else os.remove("/sd/etc/system.conf") end print("restored")'
restored
