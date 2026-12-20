# E-mail window (task 17.4c1): `mail` against the real window manager and card. No real
# server: with no account the Options dialog opens and the status line says so (every status
# line is also on stderr); with an account on a refused port the window stays up and the
# error is on its status line. Folders, the list, sync and the dialog's fields are by hand
# (COVERAGE "Checks by hand").
% needs card
% timeout 90

$ mail
...
~ mail: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true
$ HOME=/sd/tmp/bt
$ rm -f .mail-password .mail-signature

# --- no [mail] user: the Options dialog opens over the window; Cancel is by hand
$ config get mail.user; echo ok
ok
$ lua -e 'P=require("posix") e=P.open("m1.err","w") w=P.spawn({"/sys/wm/mail"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Mail"
~ window \d+: client \d+, .* "Mail options"
...
$ cat m1.err
mail: No account: Mail > Options...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- an account on a refused port: the window stays, the error is the status line
$ config set mail.user nobody@example.com
$ config set mail.imap 127.0.0.1:5399
$ printf 'secret\n' > .mail-password
$ lua -e 'P=require("posix") e=P.open("m2.err","w") w=P.spawn({"/sys/wm/mail"}, {stderr=e}) P.sleep(4) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Mail"
...
$ cat m2.err
mail: Connecting...
~ mail: 127\.0\.0\.1: .*
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- a user but no password: no dialog, a line says what to do
$ rm -f .mail-password
$ lua -e 'P=require("posix") e=P.open("m3.err","w") w=P.spawn({"/sys/wm/mail"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Mail"
...
$ cat m3.err
mail: No password: Mail > Options...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- clean up
$ config unset mail.user; config unset mail.imap
$ lua -e 'P=require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) P.sleep(1)'
