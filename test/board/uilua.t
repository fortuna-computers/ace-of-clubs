# The Lua binding of the widget library (task 9.2.14a): /sys/tests/uilua.lua starts
# /sys/wm/wm itself and checks `require 'ui'` on the board (the module, the library
# and the symbol check), one widget of each kind, a menu bar, a popup menu,
# timers, the clipboard, a dialog ended by a timer, fd watches (9.2.16: a
# LuaSocket loopback connection through the dirty re-fire, a posix pipe) and
# ui.run ending with the last window. The behavior is host-tested (programs/lualib/ui.so/test/).
% needs card
% timeout 60

$ lua /sys/tests/uilua.lua
...
~ uilua: \d+ passed, 0 failed

# --- the card is in terminal mode again
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
