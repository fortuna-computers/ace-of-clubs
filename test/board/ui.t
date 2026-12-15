# Widget library (tasks 9.2.1-9.2.17b): uitest starts /sys/wm/wm itself (its log in a
# file) and checks, against the real WM, ui_init, windows (created,
# retitled, menus, destroyed), widgets (including text fields) drawn (every batch reaches the card,
# nothing refused), THEME_GET against the [ui]/[wm] settings, THEME_CHANGED
# after `config set ui.face 7` and a reload (the old value put back), timers
# in order and on time, a group box, an image slot and a busy progress bar drawn (and the bar destroyed while busy), text areas (a log capped at 1 KB under 200 appends), a drop-down's popup window appearing and going, a tree view (three levels, a lazy node filled by UI_EXPAND, shown, removed), popup
# menus (opened by the WM, one closing the other, refusals), dialogs (centered
# over the owner and focused, ui_dialog_run's result, a message box, an input box and a font dialog, ECANCELED when the
# owner goes), an fd watch, ui_run ending with the last window,
# and no window left by a killed program. Then sh's screen is back. The
# behavior (routing, focus, painting) is host-tested in sdk/ui/test/;
# uidemo is for checks by hand.
% needs card
% timeout 60

$ /sys/tests/uitest
...
~ uitest: \d+ passed, 0 failed

# --- the card is in terminal mode again: it answers the size request
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
$ ls /mq
init
