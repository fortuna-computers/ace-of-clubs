# Settings (task 7.1): /sys/etc and /sd/etc, the `config` command, Lua's
# ace.config_*. Tests use the [bt] section only. Runs in test mode (settings in RAM, the card's /sd/etc/system.conf neither read
# nor written), so editing the file by hand is not tried here (COVERAGE).

# Needs the settings of a fresh boot.
% reboot
# --- test mode: the settings the runner starts with, whatever the card holds
$ config get init.session
sh
$ config get init.services | wc -c
1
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
$ config set bt.other 1
$ config unset bt.name; config get bt.name
? 1
$ config unset bt.name
$ config unset bt.other; config | grep 'bt\.'
? 1

# --- gpu.clock_khz is not validated by config (the kernel checks it at boot)
$ config set gpu.clock_khz abc; config get gpu.clock_khz; config unset gpu.clock_khz
abc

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

# --- Lua
$ lua -e 'local a = require("ace") print(a.config_set("bt", "lua", "v"), a.config_get("bt", "lua"), a.config_get("bt", "nope"), a.config_get("bt", "nope", "dflt"), a.config_has("bt", "lua"), a.config_has("bt", "nope"))'
~ true\s+v\s+nil\s+dflt\s+true\s+false
$ lua -e 'local a = require("ace") for _, e in ipairs(a.config_entries()) do if e.section == "bt" then print(e.key, e.value, e.from_sd) end end'
~ lua\s+v\s+true
$ lua -e 'local a = require("ace") print(a.config_unset("bt", "lua"), a.config_get("bt", "lua"))'
~ true\s+nil
$ lua -e 'print(require("ace").config_set("bt", "x", "two\nlines"))'
~ nil\s+config_set: Invalid argument\s+22
