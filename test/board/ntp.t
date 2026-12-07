# NTP (task 8.3): the ntp command, the settings and Lua's ace.ntp_*. Works
# without a network: `ntp sync` rereads the settings and stops at once when
# NTP is off or has no offset; with the offset set it either syncs (Wi-Fi
# up: the clock then moves to the bench's -03:00) or says Wi-Fi is not
# connected. The real server is tried by hand. The card's
# /sd/etc/system.conf is saved first and put back at the end.
% timeout 60

$ lua -e 'local f = io.open("/sd/etc/system.conf") if f then io.open("/sd/tmp/bt/saved.conf", "w"):write(f:read("a")):close() f:close() print("saved") else print("none") end'
~ saved|none

# --- built-in settings
$ config get ntp.enabled
yes
$ config get ntp.server
pool.ntp.org
$ config get ntp.interval
3600

# --- no offset
$ config unset clock.utc_offset
$ ntp sync
ntp: clock.utc_offset is not set
? 1
$ ntp | grep '^state'
state:      no offset
$ ntp | grep -c 'config set clock.utc_offset'
1

# --- a bad offset
$ config set clock.utc_offset bogus
$ ntp sync
ntp: bad clock.utc_offset "bogus"
? 1
$ ntp | grep '^last error'
last error: bad clock.utc_offset "bogus"

# --- a good offset
$ config set clock.utc_offset -03:00
$ lua -e 'require("ace").ntp_sync()'; ntp | grep '^utc offset'
utc offset: -03:00
$ ntp | grep '^state'
~ state:\s+(waiting|synced)

# --- off
$ config set ntp.enabled no
$ ntp sync
ntp: off (ntp.enabled is no)
? 1
$ ntp | grep '^state'
state:      off
$ config set ntp.enabled yes

# --- a bad interval falls back to 3600
$ config set ntp.interval 5
$ lua -e 'require("ace").ntp_sync()'; ntp | grep '^interval'
interval:   3600 s
$ config set ntp.interval 7200
$ lua -e 'require("ace").ntp_sync()'; ntp | grep '^interval'
interval:   7200 s

# --- usage
$ ntp foo
usage: ntp [sync]
? 2
$ ntp sync now
usage: ntp [sync]
? 2

# --- Lua
$ lua -e 'local s = require("ace").ntp_status() print(s.state, s.server, s.utc_offset, s.interval)'
~ (waiting|synced)\s+pool\.ntp\.org\s+-180\s+7200
$ lua -e 'print(require("ace").ntp_sync())'
true

# --- put the settings back
$ config unset ntp.interval; config unset clock.utc_offset; config unset ntp.enabled
$ lua -e 'local f = io.open("/sd/tmp/bt/saved.conf") if f then io.open("/sd/etc/system.conf", "w"):write(f:read("a")):close() f:close() else os.remove("/sd/etc/system.conf") end print("restored")'
restored
