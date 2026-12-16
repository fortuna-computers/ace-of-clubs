-- Checked only (make teal-check), never run: the ui module with the right types.
local ui = require("ui")
local posix = require("posix")

local win = ui.window{ title = "Hello", w = 200, h = 80, resizable = true }
local lbl: ui.Label = win:label{ x = 5, y = 5, w = 100, h = 16, text = "hi", align = "center" }
lbl.text = "x"
local btn = win:button{ x = 10, y = 10, w = 80, h = 24, text = "Quit",
   onclick = function(b: ui.Button) b.parent:destroy(); win:destroy() end }
local chk = win:check{ x = 0, y = 0, w = 50, h = 16, text = "c", checked = true, onchange = function(c: ui.Check) print(c.checked) end }
local rad = win:radio{ x = 0, y = 0, w = 50, h = 16, text = "r" }
print(win:selected_radio() ~= nil, rad.selected, chk.checked, btn.kind)
local fld = win:field{ x = 0, y = 0, w = 80, h = 20, password = false, max_length = 20 }
local i, j = fld:selection()
fld:select(i, j)
local area = win:area{ x = 0, y = 0, w = 80, h = 60, nowrap = true, readonly = false }
area:append("text")
fld:edit("copy")
local sc = win:scroll{ x = 0, y = 0, w = 16, h = 60, vertical = true, min = 0, max = 100, page = 10 }
sc.value = 5
local lst = win:list{ x = 0, y = 0, w = 80, h = 60, multi = true, items = { "a", { "b", 42 } } }
local row = lst:add("c", { any = "value" })
lst:insert(1, "z")
lst:select(row)
lst:show(row)
print(lst:text(1), lst:value(1), lst.count, lst.selected, lst:is_selected(1))
lst:remove(1); lst:select_none(); lst:clear()
local dd = win:dropdown{ x = 0, y = 0, w = 80, h = 20, items = { "x", "y" }, rows = 4 }
dd.selected = 2
local grp = win:group{ x = 0, y = 0, w = 100, h = 60, text = "g" }
grp:button{ x = 1, y = 1, w = 10, h = 10, text = "in" }
local pb = win:progress{ x = 0, y = 0, w = 100, h = 16, min = 0, max = 10, value = 3, show_text = true }
pb.busy = false

local img = ui.image{ file = "/sys/x.fvb" }
win:image{ x = 0, y = 0, w = img.w, h = img.h, image = img, frame = true }
img:free()

local custom = win:widget{ x = 0, y = 0, w = 50, h = 50, focusable = true,
   onpaint = function(w: ui.Custom, r: ui.PaintRect)
      w:draw_rect(r.x, r.y, r.w, r.h, "field", true)
      w:draw_text(2, 2, "t", 0, "face")
      w:draw_image(0, 0, img)
      print(w:text_width("t"), w.font_height)
   end,
   onmousedown = function(w: ui.Custom, m: ui.MouseEvent): boolean
      w:capture()
      return m.buttons.left and m.button == "left"
   end,
   onkeydown = function(_: ui.Custom, k: ui.KeyEvent): boolean return k.key == "enter" end }
custom:invalidate()

win.menu = { { "File", { "Open...", id = "open", key = "Ctrl+O" }, "-", { "Quit", id = "quit", disabled = true } } }
win.onmenu = function(_: ui.Base, id: any) print("picked", id) end
custom:popup_menu(1, 1, { { "A", id = 1 } })
win.onclose = function(w: ui.Window) w:destroy() end
win.default = btn

local t = ui.timer(100, function(tm: ui.Timer) tm:cancel() end, true)
print(t:active(), ui.color("face"), ui.fd(), ui.next_timeout(), ui.clipboard())
ui.set_clipboard("x")
local r, w = posix.pipe()
local watch = ui.watch(r, "r", function(wt: ui.Watch, ev: string) if ev == "rh" then wt:cancel() end end)
watch.events = "w"
print(w:fileno(), watch.active)

local name = ui.input_box{ title = "Name", prompt = "Your name?", text = "Ada" }
print(name)
local d = ui.dialog{ owner = win, title = "d", w = 100, h = 50, ondone = function(_: ui.Dialog, res: ui.DialogResult) print(res) end }
d:button{ x = 1, y = 1, w = 10, h = 10, text = "ok" }
local res, err = d:run()
d:close("ok")
print(res, err)
local answer = ui.message_box{ owner = win, title = "t", text = "sure?", buttons = "yesno", icon = "question", default = 2 }
print(answer == "yes")

ui.init()
ui.dispatch()
ui.run()
ui.quit()
ui.exit()
