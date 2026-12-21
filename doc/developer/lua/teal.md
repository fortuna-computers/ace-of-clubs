# Teal cheatsheet

Teal is Lua with types. A `.tl` file is Lua code plus annotations; the compiler
`tl` checks them and then removes them, leaving plain Lua 5.5. Types catch typos,
wrong arguments and `nil` mistakes before the program runs, which helps most on a
computer where a run takes a while to start. This page is for someone who already
knows Lua; upstream's tutorial (see "More") goes slower.

```sh
tl check main.tl     # type-check only
tl run main.tl a b   # check, then run (a and b go to arg)
tl gen main.tl       # write main.lua, plain Lua, next to it
```

All options of `tl` are on its page: [tl](../../user/apps/posix/tl.md).

## Variables and functions

A type follows a colon. Where the compiler can see the type, you leave it out.

```teal fragment
local n: integer = 3        -- whole numbers
local x: number = 1.5       -- any number (integers are numbers too)
local s: string = "hi"
local ok: boolean = true
local count = 0             -- inferred: integer
local name: string          -- declared, nil until assigned

local function area(w: number, h: number): number
   return w * h
end

local function divmod(a: integer, b: integer): integer, integer
   return a // b, a % b
end

local function greet(who?: string): string   -- ? = optional argument
   return "hello " .. (who or "world")
end

local function sum(...: number): number      -- varargs have a type too
   local t: number = 0
   for _, v in ipairs({...}) do t = t + v end
   return t
end
```

`integer` is a whole number, `number` is any number. Passing an integer where a
number is expected works; the other way round is an error, and `local t = 0` makes
`t` an `integer`, so a later `t = t + 1.5` fails: declare `local t: number = 0`.

## Tables

```teal fragment
local list: {integer} = {1, 2, 3}          -- array of integers
local map: {string:integer} = { a = 1 }    -- keys are strings, values integers
local pair: {number, string} = {1, "x"}    -- tuple: fixed length and types
local grid: {{integer}} = { {1, 2}, {3, 4} }

for i, v in ipairs(list) do print(i, v) end
for k, v in pairs(map) do print(k, v) end
```

`ipairs` needs an array; on a map `tl` reports an error. An array holds one type:
`{1, "a"}` is a tuple, not a `{integer}`.

## record

A record is a table with known fields. Fields are optional to set (they are `nil`
until assigned); a field that is not declared is an error.

```teal fragment
local record Point
   x: number
   y: number
end

local p: Point = { x = 1, y = 2 }
print(p.x + p.y)

-- Methods: the first argument is self.
function Point:length(): number
   return math.sqrt(self.x ^ 2 + self.y ^ 2)
end

-- A record can hold nested types and a metamethod.
local record Vec
   n: integer
   record Item
      name: string
   end
   metamethod __add: function(a: Vec, b: Vec): Vec
   metamethod __call: function(self: Vec, k: integer): integer
end
```

Records are also how a module is described (see "Modules" below).

## enum, interface, type

```teal fragment
local enum Mode
   "read"
   "write"
end

local function open(path: string, m: Mode) end
open("/sd/x", "read")        -- ok
open("/sd/x", "append")      -- error: not in the enum

local interface Shape
   name: string
   area: function(self: Shape): number
end

local record Square is Shape
   side: number
end

local type Matrix = {{number}}   -- an alias
```

An enum is a string with a fixed set of values. A record that `is` an interface
has its fields.

## Generics

```teal fragment
local function first<T>(a: {T}): T
   return a[1]
end

local record Stack<T>
   items: {T}
end

local function push<T>(s: Stack<T>, v: T)
   table.insert(s.items, v)
end

local n: integer = first({10, 20})
```

## Unions, `is` and `as`

```teal fragment
local function describe(v: string | integer): string
   if v is string then
      return "string " .. v        -- v is a string in this branch
   else
      return "number " .. v        -- and an integer here
   end
end

local raw: any = io.read()
local line = raw as string          -- cast: you promise it is a string
```

`x is T` tests the type at run time and narrows it inside the `if`. `as` only
changes what the compiler believes: use it for `any` values, as in the Ace's
`.d.tl` files where a function returns different things.

## nil

A variable of any type can hold `nil` in Teal, and `tl` does not force you to test
for it, so the checks are on you. Test before using:

```teal fragment
local f, err = io.open("/sd/x")
if not f then
   print("cannot open: " .. err)
   return
end
print(f:read("a"))
```

A function that can fail declares it: `function(): string, string` returns the
text and, on failure, nothing and an error text (`nil, "message"`, as in Lua).

## global

A new global must be declared, with its type; assigning to a name that is neither
local nor declared is the error `unknown variable`:

```teal fragment
global counter: integer = 0
global function reset() counter = 0 end
```

Prefer a `local`.

## Modules

A module is a `.tl` file that returns a record, and `require` finds it as it
finds `.lua` files (`package.path`, which includes `/sys/lualib` and the program's
folder; see [lua](../../user/apps/posix/lua.md)).

```teal fragment
-- shapes.tl
local record shapes
   record Point
      x: number
      y: number
   end
   distance: function(a: shapes.Point, b: shapes.Point): number
end

function shapes.distance(a: shapes.Point, b: shapes.Point): number
   return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2)
end

return shapes
```

```teal fragment
-- main.tl
local shapes = require("shapes")
local d: number = shapes.distance({ x = 0, y = 0 }, { x = 3, y = 4 })
```

To use existing Lua code (a `.lua` file or a C module `.so`) from Teal, write a
declaration file `NAME.d.tl` next to it: it holds only types and `tl` reads it
instead of the code.

```teal fragment
-- util.d.tl, for util.lua
local record util
   trim: function(s: string): string
end
return util
```

For a quick job, `local util = require("util") as any` skips the checking. The Ace
ships declarations for its own modules in `/sys/lualib/`: `posix`, `ace`, `game`,
`ui`, `socket` (with `socket.http`, `socket.url`, `ltn12` and `mime`) and `ssl`
(with `ssl.https`). `require("posix")` in a `.tl` file is therefore type-checked
against `posix.d.tl`; the Lua pages of this section show the same functions.

Lua 5.5 has features Teal 0.24.8 does not know. `/sys/lualib/lua55.d.tl` adds
`warn`; `table.create` and `collectgarbage("param", ...)` are not declared, so
call them through `(table as any).create(...)`.

## Examples

A file read with error handling (`posix`, whose failures return `nil, message,
errno`):

```teal
local posix = require("posix")

local function read_all(path: string): string, string
   local f, err = posix.open(path, "r")
   if not f then
      return nil, err
   end
   local parts: {string} = {}
   while true do
      local chunk = f:read(512)
      if not chunk or #chunk == 0 then break end
      table.insert(parts, chunk)
   end
   f:close()
   return table.concat(parts)
end

local text, err = read_all(arg[1] or "/sys/etc/hostname")
if text then
   io.write(text)
else
   io.stderr:write("read failed: ", err, "\n")
   os.exit(1)
end
```

A window with a label and a button (see [ui](lua-ui.md)):

```teal
local ui = require("ui")

local win = ui.window{ title = "Counter", w = 180, h = 90 }
local label = win:label{ x = 10, y = 10, w = 160, h = 16, text = "0" }
local count = 0

win:button{ x = 10, y = 40, w = 70, h = 24, text = "Add",
   onclick = function(_: ui.Button)
      count = count + 1
      label.text = tostring(count)
   end }
win:button{ x = 90, y = 40, w = 70, h = 24, text = "Quit",
   onclick = function(_: ui.Button) win:destroy() end }
win.onclose = function(w: ui.Window) w:destroy() end

ui.run()
```

A game skeleton (the `game` library, [game.lua](../../game/game-lua.md)). It is checked
here and runs with `tl run`; running a `.tl` file straight with the `game`
program is coming:

```teal
local game = require("game")

local x: number = 0

function game.update(dt: number)
   if game.keyboard.isDown("right") then x = x + 60 * dt end
   if game.keyboard.isDown("left") then x = x - 60 * dt end
   if game.keyboard.isDown("escape") then game.event.quit() end
end

function game.draw()
   game.graphics.clear()
   game.graphics.setColor(4)
   game.graphics.rectangle("fill", x, 100, 16, 16)
   game.graphics.print("Arrows move, Esc quits", 4, 4)
end

game.run()
```

## The most common errors

`tl` prints `FILE:LINE:COLUMN: message`. These are the ones you will meet first
(the messages are from `tl` 0.24.8).

| Message | Usual fix |
|---|---|
| `in local declaration: n: got string "x", expected integer` | The value has another type: fix it, or declare the variable `: string`. Also appears as `in assignment`, `in return value`, `in record field`. |
| `argument 1: got string "x", expected integer` | A call passes the wrong type; the number is the argument's position. |
| `wrong number of arguments (given 0, expects 1)` | Pass the missing value, or mark the parameter optional with `?`. |
| `unknown variable: name` | A typo, a missing `local`, or a name that needs `require` first. |
| `invalid key 'y' in record 'r' of type R` | The record has no such field: add it to the `record`, or fix the spelling. |
| `in local declaration: p: unknown field y` | The same, in a table constructor `{ y = 2 }`. |
| `cannot index key 'x' in variable 't' of type {string}` | An array is indexed by number; use a `record` or a `{string:T}` map for names. |
| `attempting ipairs on something that's not an array` | `ipairs` on a map: use `pairs`. |
| `cannot use operator '+' for types string \| integer and string "a"` | A union: narrow it with `if v is string then`. |
| `in local declaration: u: got {integer \| string "a"}, expected {integer}` | The array literal mixes types; split it or make the declared type wider. |
| `module not found: 'name'` | No `name.tl`, `name.lua` or `name.d.tl` on `package.path`; check the name and the folder. |

A warning (`unused variable`, `unused argument`) does not fail the check. Name
a deliberately unused one `_`, or `tl check --wdisable unused`.

## More

- Upstream's Teal tutorial covers everything here and more, more slowly. It is
  not shipped with the system: read it on the Teal project's site
  (github.com/teal-language/tl, the `docs` folder).
- The [IDE](../../user/apps/gui/ide.md) runs Teal projects (`main.tl` with
  `tl run`), checks them (Run > Check, Ctrl+F7), builds them to Lua and goes to
  definitions; New Project can make a Teal project.
