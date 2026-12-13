# Plan 9.2.19c3: vi mode in the code editor widget

## Goal
Connect the vi engine (`sdk/ui/code/code_vi.c`, c1/c2) to the `ui_code` widget: a switch, key routing, block cursor, visual selection drawing, the status event for the app, ex commands to the app, the clipboard. Needs 9.2.19a2 and c2.

## Decisions
`modules/apps/code-editor.md`, "Code editor (9.2.19)" (vi mode). Defaults sheet agreed with Andre:
- The app draws mode, command line and messages; the widget only emits them. While `:` or `/` is being typed, the focus stays on the widget, which edits the line.
- `:<number>` (and `:s`, c4) run in the widget; any other `:` command goes to the app as `UI_CODE_COMMAND`; if no callback is set, the message becomes "Not an editor command: <cmd>".
- Esc is always consumed in vi mode (never cancels a dialog). Ctrl+Tab still moves the focus. Ctrl+Z/Y = `u`/Ctrl-R.
- Yank/delete text goes to the WM clipboard too; `p`/`P` paste the clipboard when it differs from what the widget last put there (clipboard=unnamed).

API (`ui_code.h`; events at the end of `ui.h`'s enum):
```c
typedef enum { UI_CODE_VI_NORMAL, UI_CODE_VI_INSERT, UI_CODE_VI_REPLACE, UI_CODE_VI_VISUAL,
               UI_CODE_VI_VISUAL_LINE, UI_CODE_VI_PENDING, UI_CODE_VI_CMDLINE } ui_code_vi_mode;
typedef struct {
    ui_code_vi_mode mode;
    const char *cmdline;    // ":wq", "/foo"; "" when none
    int cmd_cursor;         // byte offset in cmdline
    const char *message;    // "" when none
} ui_code_vi_status;
int ui_code_set_vi(ui_widget *w, bool on);   // on: normal mode; off: drops a pending command
bool ui_code_vi(ui_widget *w);
int ui_code_vi_status(ui_widget *w, ui_code_vi_status *s);   // strings valid until the next key
// Events: UI_CODE_VI_STATUS (arg const ui_code_vi_status *): after any change of mode,
// cmdline, cmd_cursor or message (also from the program's set_vi).
//         UI_CODE_COMMAND (arg const char *: the command without ':'), e.g. "w", "wq", "e foo.lua".
```
An exception to "program calls are silent": `UI_CODE_VI_STATUS` fires on `ui_code_set_vi` too, so the app's status bar always matches (note in OPEN_QUESTIONS).

## Steps
1. Widget state: a `code_vi` (c1) created by `ui_code_set_vi(true)`, freed on off/destroy; hooks: `yank` → `ui_clip_set_text` and remember the text; `paste` → `ui_clip_text`, used only if it differs from the remembered text; `command` → emit `UI_CODE_COMMAND`; `page_rows` from the view height; tab settings from the widget.
2. Keys: in vi mode, `UI_MSG_KEY_DOWN`/`UI_MSG_CHAR` go to `code_vi_key` first (with the key's hid, mods and ch); 0 → the widget's own handling (insert mode only; in normal mode unconsumed keys bubble). After each key: apply `cursor`/`anchor` (visual: draw the selection; `V` whole lines), scroll into view, emit `UI_CHANGED` if `changed`, `UI_CODE_CURSOR` if moved, `UI_CODE_VI_STATUS` if mode/cmdline/message changed.
3. Mouse in vi mode: a click in normal mode places the cursor (clamped to the last character); a drag starts charwise visual; double-click selects the word in visual mode.
4. Cursor drawing: normal/visual/pending: a filled block on the character (`FIELD_TEXT` block, the character in `FIELD`), not blinking (vim's GUI default blinks; keep it steady); insert: a2's bar; replace: an underline block.
5. If folding (d) is in, map `zc zo za zM zR` to `ui_code_fold` calls (else d adds them).
6. uitest `test_code_vi` (set_vi, keys through the real dispatch, status events, `:w` command event, clipboard round trip); uidemo's code window: a "vi mode" check box and a status label showing the status event (mode + cmdline + message), and `:w`/`:q` handled (q closes the window). Code map; COVERAGE.

## Tests
Host (`test_ui_code.c`, fake backend): set_vi emits status NORMAL; `i` → INSERT status; Esc → NORMAL and cursor moves left one; `:` then `w` then Enter → UI_CODE_COMMAND "w" and status back to NORMAL with empty cmdline; no command callback → message "Not an editor command: w"; `:5` moves to line 5; `yy` sets the fake clipboard; `p` after another client sets the clipboard pastes that text; Esc inside a dialog with vi on doesn't end the dialog; Ctrl+Tab bubbles; `v` + `l` draws a 2-char selection; block cursor painted on a normal-mode cursor; turning vi off in insert mode leaves normal widget editing.
By hand: block cursor look, uidemo status label.

## Open
- Steady (non-blinking) block cursor; status event on `ui_code_set_vi`.
