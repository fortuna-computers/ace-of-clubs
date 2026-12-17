# E-mail client (task 8.18f): `mail` against the real window manager and card: no WM (exit 1),
# then with no account set up the main window "Mail" and the Account dialog open and go away
# with the program, nothing on stderr. The IMAP side (folders, list, reading) needs a real
# server: a check by hand (COVERAGE.md "Checks by hand"); the parsers, the clients and the
# cache are host-tested.
% needs card
% timeout 60

$ mail
...
~ mail: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- no account: the window and the Account dialog
$ lua -e 'P=require("posix") f=P.open("mail.log","w") w=P.spawn({"/sys/wm/mail"},{stderr=f}) P.sleep(4) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Mail".*
...
~ window \d+: client \d+, .* "Mail account".*
...
$ wc -c < mail.log
~ \s*0
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true

# --- the card is in terminal mode again
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
