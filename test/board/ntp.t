# NTP (task 8.3): the ntp command, the settings and Lua's ace.ntp_*. Works
# without a network: `ntp sync` rereads the settings and stops at once when
# NTP is off. The clock holds UTC (16.51): the offset only sets the zone
# that localtime shows. The real server is tried by hand.
% timeout 60

# --- built-in settings
$ config get ntp.enabled
yes
$ config get ntp.server
pool.ntp.org
$ config get ntp.interval
3600

# --- no offset: UTC, and NTP does not wait for it
$ config unset clock.utc_offset
$ lua -e 'require("ace").ntp_sync()'; ntp | grep '^utc offset'
utc offset: +00:00
$ ntp | grep '^state'
~ state:\s+(waiting|synced)
$ lua -e 'local t = os.time() print(os.date("*t", t).hour == os.date("!*t", t).hour)'
true

# --- a bad offset is UTC too, and says so
$ config set clock.utc_offset bogus
$ lua -e 'require("ace").ntp_sync()'; ntp | grep '^last error'
last error: bad clock.utc_offset "bogus"
$ ntp | grep '^utc offset'
utc offset: +00:00

# --- a good offset: the zone (TZ) follows it at once; time() stays UTC
$ config set clock.utc_offset -03:00
$ lua -e 'require("ace").ntp_sync()'; ntp | grep '^utc offset'
utc offset: -03:00
$ ntp | grep '^state'
~ state:\s+(waiting|synced)
$ lua -e 'local t = os.time() print((os.date("!*t", t).hour - os.date("*t", t).hour) % 24)'
3
$ config set clock.utc_offset +05:30
$ lua -e 'local t = os.time() print((os.date("*t", t).min - os.date("!*t", t).min) % 60)'
30
$ config set clock.utc_offset -03:00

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
