-- Teal declarations for ui (doc/developer/lua/lua-ui.md). Errors raise, so the
-- functions list only the success results (a dialog's "canceled"/"disconnected"
-- are results, not errors).

-- ---- Events the handlers get -------------------------------------------------

local interface Rect
   x: integer
   y: integer
   w: integer
   h: integer
end

local record ui
   -- onpaint's `r`: the area to repaint.
   type PaintRect = Rect

   record Buttons
      left: boolean
      right: boolean
      middle: boolean
   end

   record Mods
      shift: boolean
      ctrl: boolean
      alt: boolean
      super: boolean
   end

   -- onmousedown, onmouseup, onmousemove, onwheel.
   record MouseEvent
      x: integer
      y: integer
      button: string -- "left", "right" or "middle"
      buttons: Buttons
      mods: Mods
      inside: boolean -- up only
      double: boolean -- down only
      wheel: integer
   end

   -- onkeydown, onkeyup, onchar.
   record KeyEvent
      hid: integer
      key: string -- lowercase: "left", "enter", "f5", "a"
      char: string
      mods: Mods
   end

   -- oncontext's table.
   record ContextEvent
      x: integer
      y: integer
      keyboard: boolean
   end

   -- A menu item is a label ("-" is a separator) or a table {label, id=, key=,
   -- disabled=, checked=}; an item holding item tables is a submenu; a bar entry
   -- is a title followed by its items. The tables mix array and named fields,
   -- and `id` may be any value, so a menu is a list of `any`.
   type Menu = {any}

   -- A color: a palette index 0-15, or "face", "text", "text_disabled", "edge",
   -- "bevel_light", "bevel_dark", "field", "field_text", "highlight",
   -- "highlight_text" or "focus".
   type Color = integer | string

   -- "ok", "cancel", "yes", "no", or an integer (0, or 5 and more).
   type DialogResult = string | integer

   record Timer
      cancel: function(self: Timer)
      active: function(self: Timer): boolean
   end

   record Watch
      target: integer -- read-only
      events: string -- "r", "w" or "rw"; can be set
      active: boolean -- read-only
      cancel: function(self: Watch)
   end

   record Image
      w: integer
      h: integer
      slot: integer
      free: function(self: Image)
   end

   record ImageOpts
      file: string
      data: string
   end

   -- ---- Widgets ---------------------------------------------------------

   -- Properties, methods and handlers of every widget but a list's (whose
   -- `text` is a method); Widget adds `text`.
   interface Base
      x: integer
      y: integer
      w: integer
      h: integer
      enabled: boolean
      visible: boolean
      focused: boolean -- writing true focuses
      font: integer | string -- 0-4, or the path of an .fvf file
      tab_index: integer
      focusable: boolean
      data: any -- any Lua value of yours
      parent: Base -- read-only
      window: Base -- read-only; a Window
      kind: string -- read-only
      alive: boolean -- read-only

      destroy: function(self: Base)
      focus: function(self: Base)
      move: function(self: Base, x: integer, y: integer, w: integer, h: integer)
      invalidate: function(self: Base, x?: integer, y?: integer, w?: integer, h?: integer)
      edit: function(self: Base, action: string) -- "cut", "copy", "paste" or "select_all"
      popup_menu: function(self: Base, x: integer, y: integer, items: Menu)
      selected_radio: function(self: Base): Radio

      oncontext: function(w: Base, e: ContextEvent)
      onmenu: function(w: Base, id: any) -- id: the item's id, any value
      onmenuclosed: function(w: Base)
      ondestroy: function(w: Base)
   end

   interface Widget is Base
      text: string
   end

   -- Drawing methods (a custom widget's onpaint only) and the low-level handlers.
   record Custom is Widget
      font_height: integer
      capture: function(self: Custom)
      text_width: function(self: Custom, s: string): integer
      draw_rect: function(self: Custom, x: integer, y: integer, w: integer, h: integer, color: Color, fill?: boolean)
      draw_line: function(self: Custom, x1: integer, y1: integer, x2: integer, y2: integer, color: Color)
      draw_circle: function(self: Custom, cx: integer, cy: integer, r: integer, color: Color, fill?: boolean)
      draw_text: function(self: Custom, x: integer, y: integer, s: string, fg: Color, bg?: Color)
      draw_bevel: function(self: Custom, x: integer, y: integer, w: integer, h: integer, sunken?: boolean)
      draw_focus: function(self: Custom, x: integer, y: integer, w: integer, h: integer)
      clip: function(self: Custom, x: integer, y: integer, w: integer, h: integer)
      draw_image: function(self: Custom, x: integer, y: integer, image: Image)

      -- A handler returns true when it handled the message.
      onpaint: function(w: Custom, r: PaintRect)
      onmousedown: function(w: Custom, m: MouseEvent): boolean
      onmouseup: function(w: Custom, m: MouseEvent): boolean
      onmousemove: function(w: Custom, m: MouseEvent): boolean
      onwheel: function(w: Custom, m: MouseEvent): boolean
      onkeydown: function(w: Custom, k: KeyEvent): boolean
      onkeyup: function(w: Custom, k: KeyEvent): boolean
      onchar: function(w: Custom, k: KeyEvent): boolean
      onenter: function(w: Custom): boolean
      onleave: function(w: Custom): boolean
      onfocusin: function(w: Custom): boolean
      onfocusout: function(w: Custom): boolean
      ontheme: function(w: Custom): boolean
      onresize: function(w: Custom, width: integer, height: integer): boolean
      onenable: function(w: Custom, enabled: boolean): boolean
   end

   record Label is Widget
      align: string -- "left", "center" or "right"
   end

   record Button is Widget
      onclick: function(w: Button)
   end

   record Check is Widget
      checked: boolean
      onchange: function(w: Check)
   end

   record Radio is Widget
      selected: boolean -- only true can be set
      onchange: function(w: Radio)
   end

   record Field is Widget
      password: boolean
      max_length: integer
      select: function(self: Field, i: integer, j: integer)
      selection: function(self: Field): integer, integer
      onchange: function(w: Field)
      onactivate: function(w: Field)
   end

   record Area is Widget
      nowrap: boolean -- creation only
      readonly: boolean
      max_length: integer
      append: function(self: Area, s: string)
      select: function(self: Area, i: integer, j: integer)
      selection: function(self: Area): integer, integer
      onchange: function(w: Area)
      onactivate: function(w: Area)
   end

   record Scroll is Widget
      vertical: boolean -- creation only
      min: integer
      max: integer
      page: integer
      value: integer
      step: integer
      onchange: function(w: Scroll)
   end

   -- An item of a list: a string, or {text, value}.
   type ListItem = string | {any}

   -- The rows (1-based) of a list or drop-down.
   interface Rows is Base
      count: integer -- read-only
      current: integer -- read-only; nil when there is none
      selected: integer -- the first selected row; nil: none
      items: {ListItem}
      add: function(self: Rows, text: string, value?: any): integer -- value: any Lua value of yours; returns the row
      insert: function(self: Rows, row: integer, text: string, value?: any): integer
      remove: function(self: Rows, row: integer)
      clear: function(self: Rows)
      text: function(self: Rows, row: integer): string
      value: function(self: Rows, row: integer): any
      set_text: function(self: Rows, row: integer, text: string)
      set_value: function(self: Rows, row: integer, value: any)
      is_selected: function(self: Rows, row: integer): boolean
      select: function(self: Rows, row: integer, on?: boolean)
      select_none: function(self: Rows)
   end

   record List is Rows
      multi: boolean -- creation only
      show: function(self: List, row: integer)
      onchange: function(w: List)
      onactivate: function(w: List)
   end

   record Dropdown is Rows
      rows: integer
      open: boolean
      onchange: function(w: Dropdown)
   end

   record Progress is Widget
      min: integer
      max: integer
      value: integer
      show_text: boolean
      busy: boolean
   end

   record ImageWidget is Widget
      image: Image -- nil empties it
   end

   -- ---- Constructor tables ----------------------------------------------------
   -- Every property or handler of the kind may be given too (e.g. text, onclick).

   interface Opts
      x: integer
      y: integer
      w: integer
      h: integer
      text: string
      enabled: boolean
      visible: boolean
      font: integer | string
      tab_index: integer
      focusable: boolean
      data: any -- any Lua value of yours
      oncontext: function(w: Base, e: ContextEvent)
      onmenu: function(w: Base, id: any)
      onmenuclosed: function(w: Base)
      ondestroy: function(w: Base)
   end

   record LabelOpts is Opts
      align: string
   end
   record ButtonOpts is Opts
      onclick: function(w: Button)
   end
   record CheckOpts is Opts
      checked: boolean
      onchange: function(w: Check)
   end
   record RadioOpts is Opts
      selected: boolean
      onchange: function(w: Radio)
   end
   record FieldOpts is Opts
      password: boolean
      max_length: integer
      onchange: function(w: Field)
      onactivate: function(w: Field)
   end
   record AreaOpts is Opts
      nowrap: boolean
      readonly: boolean
      max_length: integer
      onchange: function(w: Area)
      onactivate: function(w: Area)
   end
   record ScrollOpts is Opts
      vertical: boolean
      min: integer
      max: integer
      page: integer
      value: integer
      step: integer
      onchange: function(w: Scroll)
   end
   record ListOpts is Opts
      multi: boolean
      items: {ListItem}
      selected: integer
      onchange: function(w: List)
      onactivate: function(w: List)
   end
   record DropdownOpts is Opts
      items: {ListItem}
      selected: integer
      rows: integer
      open: boolean
      onchange: function(w: Dropdown)
   end
   record GroupOpts is Opts
   end
   record ProgressOpts is Opts
      min: integer
      max: integer
      value: integer
      show_text: boolean
      busy: boolean
   end
   record ImageOpts2 is Opts
      image: Image
      frame: boolean
   end
   -- A custom widget: the low-level handlers (the same as Custom's).
   record CustomOpts is Opts
      onpaint: function(w: Custom, r: PaintRect)
      onmousedown: function(w: Custom, m: MouseEvent): boolean
      onmouseup: function(w: Custom, m: MouseEvent): boolean
      onmousemove: function(w: Custom, m: MouseEvent): boolean
      onwheel: function(w: Custom, m: MouseEvent): boolean
      onkeydown: function(w: Custom, k: KeyEvent): boolean
      onkeyup: function(w: Custom, k: KeyEvent): boolean
      onchar: function(w: Custom, k: KeyEvent): boolean
      onenter: function(w: Custom): boolean
      onleave: function(w: Custom): boolean
      onfocusin: function(w: Custom): boolean
      onfocusout: function(w: Custom): boolean
      ontheme: function(w: Custom): boolean
      onresize: function(w: Custom, width: integer, height: integer): boolean
      onenable: function(w: Custom, enabled: boolean): boolean
   end

   -- Window, group and dialog build children.
   interface Container is Widget
      label: function(self: Container, opts: LabelOpts): Label
      button: function(self: Container, opts: ButtonOpts): Button
      check: function(self: Container, opts: CheckOpts): Check
      radio: function(self: Container, opts: RadioOpts): Radio
      field: function(self: Container, opts: FieldOpts): Field
      area: function(self: Container, opts: AreaOpts): Area
      scroll: function(self: Container, opts: ScrollOpts): Scroll
      list: function(self: Container, opts: ListOpts): List
      dropdown: function(self: Container, opts: DropdownOpts): Dropdown
      group: function(self: Container, opts: GroupOpts): Group
      progress: function(self: Container, opts: ProgressOpts): Progress
      widget: function(self: Container, opts: CustomOpts): Custom
      image: function(self: Container, opts: ImageOpts2): ImageWidget
   end

   record Group is Container
   end

   interface WindowProps is Container
      title: string
      resizable: boolean -- creation only
      menu: Menu
      default: Base
      cancel: Base
      focused_widget: Widget -- read-only
      id: integer -- read-only
      onclose: function(w: Window)
      onresize: function(w: Window, width: integer, height: integer)
      onfocus: function(w: Window, focused: boolean)
      onlost: function(w: Window)
   end

   record Window is WindowProps
   end

   record Dialog is WindowProps
      -- Runs a nested loop; returns the result, or nil and "canceled" / "disconnected".
      run: function(self: Dialog): DialogResult, string
      close: function(self: Dialog, result?: DialogResult)
   end

   record WindowOpts
      title: string
      w: integer
      h: integer
      resizable: boolean
   end

   record DialogOpts
      owner: Window
      title: string
      w: integer
      h: integer
      resizable: boolean
      ondone: function(d: Dialog, result: DialogResult)
   end

   record MessageBoxOpts
      owner: Window
      title: string
      text: string
      buttons: string -- "ok", "okcancel", "yesno" or "yesnocancel"
      icon: string -- "info", "warning", "error" or "question"
      default: integer -- 1, 2 or 3
      ondone: function(box: Dialog, result: DialogResult)
   end

   record InputBoxOpts
      owner: Window
      title: string
      prompt: string
      text: string
      password: boolean
      ondone: function(box: Dialog, result: string)
   end

   -- ---- Module functions ------------------------------------------------------

   window: function(opts: WindowOpts): Window
   init: function()
   exit: function()
   run: function()
   quit: function()
   dispatch: function()
   fd: function(): integer -- nil when there is none
   next_timeout: function(): integer -- nil when there is none
   timer: function(ms: integer, fn: function(t: Timer), repeating?: boolean): Timer
   -- target: an fd number, a posix.fd, or anything with a getfd method (LuaSocket
   -- sockets, ssl connections); fn(watch, ev), ev holding the letters r w h e.
   watch: function(target: any, events: string, fn: function(w: Watch, ev: string)): Watch
   clipboard: function(): string
   set_clipboard: function(s: string)
   color: function(role: string): integer

   dialog: function(opts: DialogOpts): Dialog
   -- Block and return the result, unless ondone is given: then the box at once.
   message_box: function(opts: MessageBoxOpts): DialogResult | Dialog
   input_box: function(opts: InputBoxOpts): string | Dialog, string
   image: function(opts: ImageOpts): Image
end

return ui
