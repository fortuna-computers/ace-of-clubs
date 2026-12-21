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
$ lua /sd/tests/bt.lua wm-start
$ HOME=/sd/tmp/bt
$ rm -f .mail-password .mail-signature

# --- no [mail] user: the Options dialog opens over the window; Cancel is by hand
$ config get mail.user; echo ok
ok
$ lua /sd/tests/bt.lua spawn m1 /sys/wm/mail
$ lua /sd/tests/bt.lua wait-window 'Mail options'
...
~ window \d+: client \d+, .* "Mail"
~ window \d+: client \d+, .* "Mail options"
...
$ lua /sd/tests/bt.lua wait-file m1.err 'No account'
$ lua /sd/tests/bt.lua stop m1
$ lua /sd/tests/bt.lua wait-no-window 'Mail options'
$ cat m1.err
mail: No account: Mail > Options...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- an account on a refused port: the window stays, the error is the status line
$ config set mail.user nobody@example.com
$ config set mail.imap 127.0.0.1:5399
$ printf 'secret\n' > .mail-password
$ lua /sd/tests/bt.lua spawn m2 /sys/wm/mail
$ lua /sd/tests/bt.lua wait-window Mail
...
~ window \d+: client \d+, .* "Mail"
...
$ lua /sd/tests/bt.lua wait-file m2.err '127.0.0.1'
$ lua /sd/tests/bt.lua stop m2
$ lua /sd/tests/bt.lua wait-no-window Mail
$ cat m2.err
mail: Connecting...
~ mail: 127\.0\.0\.1: .*
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- a user but no password: no dialog, a line says what to do
$ rm -f .mail-password
$ lua /sd/tests/bt.lua spawn m3 /sys/wm/mail
$ lua /sd/tests/bt.lua wait-window Mail
...
~ window \d+: client \d+, .* "Mail"
...
$ lua /sd/tests/bt.lua wait-file m3.err 'No password'
$ lua /sd/tests/bt.lua stop m3
$ lua /sd/tests/bt.lua wait-no-window Mail
$ cat m3.err
mail: No password: Mail > Options...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- clean up
$ config unset mail.user; config unset mail.imap
$ lua /sd/tests/bt.lua wm-stop
