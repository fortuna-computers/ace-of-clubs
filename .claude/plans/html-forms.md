# Plan: 17.3e-f, HTML forms in the document view

Two subtasks, one commit each. Needs 17.3d2 (`plans/html-model.md`).

## Goal
A page's form fields are real controls in the view; submitting raises `UI_FORM` for the
program to send (the widget does no I/O, as with `UI_LINK` and `UI_IMAGE`).

## Decisions
document.md "HTML widget (17.3)". 14.3f (90c149d) and 14.3g (1188ff2) built this under
`ui_md` and it worked (Andre): take their code from `48b938a^` (`sdk/ui/md/md_form.{c,h}`,
the field parts of `html_doc.c`, `md_layout.c`, `ui_md.c`, `ui_md.h`, their tests) and read
both commit messages; their decisions stand. Renames only:
- `UI_FORM` (appended to `sdk/ui/ui.h`'s event enum), arg `const ui_view_submit *`:
  ```c
  typedef struct {
      const char *action;   // as written; "" when the form has none (the page's own URL)
      const char *method;   // "GET" or "POST"
      const char *data;     // successful controls, application/x-www-form-urlencoded
      size_t data_len;
  } ui_view_submit;          // valid during the callback only
  ```
- Model: `ui_view_field`, `ui_view_form`, style bit `UI_VIEW_FIELD` (run style widened to
  16 bits, field index in `run.link`), as 14.3f.
- Layout: a field is an **inline object**: one `C_FIELD` cell plus `C_PAD` cells (never split
  by wrapping), the line grows to the tallest box, text on it centered (14.3f). Inline
  pictures (`C_IPIC`, 17.1h1) are the same idea: share helpers where the code allows, no
  general object framework.
- Fields in grid table cells get boxes (a form in a layout table is linearized, so its
  fields are in ordinary blocks).

## 17.3e: fields in the model and layout. Effort M.
1. `view_html.c`: `form input select option textarea button` into `ui_view_form`/
   `ui_view_field` (14.3f's rules: hidden fields have a record and no run; a select keeps the
   last `selected`, else the first; a submit input with no value shows "Submit").
2. `view_layout.c`: field boxes (`fbox`), line growth, the merged Tab order of links and
   fields (`ord`).
3. Host tests from 14.3f's: every field kind's record and box, wrapping never splits a box,
   a box wider than the line is cut to it, Tab order across links and fields, hidden fields.

## 17.3f: controls in the widget, UI_FORM. Effort M.
1. `sdk/ui/view/view_form.{c,h}` from `md_form.{c,h}`: one child widget per field box
   (`ui_field`, password `ui_field`, `ui_textedit`, `ui_check`, `ui_radio`, `ui_dropdown`,
   `ui_button`; a file input is a disabled "(not supported)" button) in a see-through pane,
   moved with the scroll, hidden out of view unless focused; Tab/Shift+Tab across links and
   fields; Enter in a text field or a submit button sends `UI_FORM`; reset rebuilds the
   form's widgets. The internal widget flags `see_through` and `tab_as` come back as 14.3g
   had them (`sdk/ui/` core).
2. `ui_view.h`: `ui_view_submit`, `UI_FORM` docs; `doc/developer/gui/ui-view.md` forms section;
   `ui.h`'s event list.
3. uidemo's "html" window gets a small form that logs the `UI_FORM` arg; uitest a check.
4. Sample `programs/tests/html/forms.html` (linked from `index.html`): a search form (GET),
   a login form (text, password, a check box, POST), a survey (radios in two groups,
   a drop-down, a text area, reset), a file input. mdview shows `UI_FORM` in its status
   line (`POST action: data`) so Andre can check what would be sent.
5. Host tests (`test_ui_view.c`, fake backend) from 14.3g's: controls made and placed, moved
   on scroll, Tab order, Enter submits GET and POST with the right encoding (spaces, `&`,
   UTF-8), unchecked boxes left out, the pressed button's name=value included, reset,
   multipart refused with a log line.

## Tests (board)
`mdview` and `ui` `.t` files. Hand checks to add to COVERAGE: `forms.html` in mdview (look,
Tab order, typing, what the status line shows on submit, scrolling with focused fields).

## Open
- 14.3g's open questions come back with the code: two radio groups interleaved on one line
  overlap their panes; moving the children on each scroll step repaints them (look and
  speed unchecked on the board). Put them in OPEN_QUESTIONS "HTML forms (17.3f)" if they
  still hold.
