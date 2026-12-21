# A tour of Lua on Ace of Clubs

This page takes you from a first script to a program with a window, using the
system's own modules. It assumes you know Lua itself (see
[Programming in Lua](https://www.lua.org/pil/) if not); every section is a
small program you can type into a file on the SD card and run with `lua FILE`.
The reference for each module is in [Lua modules](README.md).

## 1. Run a script

Lua 5.5 is the interpreter [`lua`](../../user/apps/posix/lua.md). Write your
scripts with [`vi`](../../user/apps/posix/vi.md), the Notepad or the
[IDE](../../user/apps/gui/ide.md) (which also has a Play button):

```sh
vi /sd/home/hello.lua
lua /sd/home/hello.lua
```

To run it by name, start the file with `#!/sys/sh/lua` and make it executable:
`chmod +x /sd/home/hello.lua`, then `/sd/home/hello.lua`. Write the interpreter's full
path: there is no `/usr/bin/env`.

The standard libraries work: `print`, `io`, `os.date`, `string.pack` and the
rest. What the standard library lacks (directories, processes, pipes, raw
terminal input) is in the `posix` module; the system's own calls are in `ace`.

## 2. Files and directories: `posix`

`io.open` reads and writes files. `posix` adds what `io` cannot do: list a
directory, ask about a file, make a folder. A call that fails returns
`nil, message, errno`, as `io.open` does; `assert` turns that into an error.

### Example

```lua
local posix = require "posix"

local names = assert(posix.dir("/sys"))
table.sort(names)
for _, name in ipairs(names) do
  local st = posix.stat("/sys/" .. name)
  print(string.format("%-6s %8d  %s", st.type, st.size, name))
end
```

## 3. Run other programs

`posix.spawn` starts a program beside yours; `posix.wait` collects it. A pipe
gives you its output. Ace of Clubs has no `fork`, so this is the way to run a
command (`os.execute` runs a command through `sh -c`).

### Example

```lua
local posix = require "posix"

local r, w = assert(posix.pipe())
local pid = assert(posix.spawnp({ "ls", "/sys/sh" }, { stdout = w }))
w:close()                       -- only the child writes now
local out = {}
while true do
  local chunk = r:read(512)
  if not chunk or #chunk == 0 then break end
  out[#out + 1] = chunk
end
local _, code = posix.wait(pid)
print(code, #table.concat(out))
```

## 4. The system: `ace`

`ace` has the calls that make this computer what it is: the processes and the
memory, the volumes, the settings, Wi-Fi, NTP, sound and the I2C bus. See the
examples [processes, memory and the CPU](../examples/ex-system.md),
[the settings](../examples/ex-config.md), [sound](../examples/ex-sound.md),
[Wi-Fi](../examples/ex-wifi.md) and [the I2C bus](../examples/ex-i2c.md).

### Example

```lua
local ace = require "ace"

for _, m in ipairs(ace.mounts()) do
  print(m.path, m.type, m.free // 1024 .. " KB free")
end
print(ace.temperature() .. " C")
ace.beep()
```

## 5. The network: `socket` and `ssl`

With Wi-Fi connected, [LuaSocket](lua-socket.md) gives you TCP and UDP, and
`socket.http` fetches pages; [`ssl`](lua-ssl.md) adds HTTPS. The clock must be
set for HTTPS (certificates have dates): see [NTP](../examples/ex-ntp.md).

### Example

```lua
local https = require "ssl.https"

local body, code = https.request("https://example.com/")
print(code, body and #body)
```

## 6. A window: `ui`

[`ui`](lua-ui.md) is the widget library of the window manager. A window holds
widgets; you give each a handler (`onclick`...) and call `ui.run()`, which
returns when the last window closes. It needs the window manager (the default
session).

### Example

```lua
local ui = require "ui"

local win = ui.window{ title = "Counter", w = 160, h = 90 }
local label = win:label{ x = 10, y = 10, w = 140, h = 20, text = "0" }
local n = 0
win:button{ x = 10, y = 40, w = 80, h = 24, text = "Add",
            onclick = function() n = n + 1; label.text = tostring(n) end }
ui.run()
```

## 7. A game: `game`

[`game`](../../game/game-lua.md) is a small version of LÖVE: you define `update` and
`draw` callbacks and call `game.run()`. Run the file with `lua`, or with the
[`game`](../../user/apps/gui/game.md) program, which also adds a window title
and a folder's `main.lua`. The [game tutorial](../../game/game-tutorial.md) builds a
whole game.

### Example

```lua
local game = require "game"

local x = 0
function game.update(dt)
  x = (x + 80 * dt) % 320
  if game.keyboard.isDown("escape") then game.event.quit() end
end

function game.draw()
  game.graphics.clear()
  game.graphics.setColor(4)
  game.graphics.rectangle("fill", x, 110, 20, 20)
end

game.run()
```

## 8. Your own modules

A `.lua` file in `/sd/lib/lua/` is found by `require`, as is a C module (a
`.so`): see [Getting started with the SDK](../getting-started-sdk.md). To keep
a script running in the background across boots, make it a
[service](../examples/ex-service.md).

## Typed Lua: Teal

The same programs can be written in [Teal](teal.md), Lua with type
annotations: `tl check` finds typos and `nil` mistakes before the program runs.
The [Teal cheatsheet](teal.md) shows the syntax and the Ace's declarations for
the modules above.

## Where next

- The [examples](../examples/README.md): small programs, each in C and Lua.
- `/sys/demos/uidemo.lua`, and `luasocket.lua` and `gamelua.lua` in `/sd/tests`
  (unpack them first, see [the ROM disk](../../internals/filesystems.md#the-rom-disk); they are in the
  firmware's `programs/tests/`) use whole modules.
