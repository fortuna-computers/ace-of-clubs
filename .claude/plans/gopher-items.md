# 17.1e: `gopherwin` item actions and Find

## Goal
Everything a menu link can point to besides menus and text, plus Find in page and Save Page As. After this, `gopherwin` does all that the terminal `gopher` does.

Needs 17.1c (`ui_md_find`) and 17.1d (`gopherwin`).

## Decisions
- `.claude/modules/apps/gopher.md`, entry "Gopher GUI (17.1)", item "Items"; `.claude/modules/apps/markdown.md`, "Find in the Markdown view (17.1c)".
- What the code needs beyond the entries:
  - **Search (7):** `ui_input_box_run`-style blocking box (`sdk/ui/ui.h:1003`), title "Search", prompt the item's display text; OK with text sets `has_query`/`query` (`gopher_url_t`, max `GOPHER_QUERY_MAX`) and opens the result as a menu. A search URL that already has a query (from history or the address field) opens without asking.
  - **Binary and every other download type** (actions `GOPHER_ACT_BINARY`, and image types until 17.1g): `ui_file_dialog_run(UI_FILE_SAVE, ...)` with the selector's last path part as the name, in the folder of the last save. The worker gains a file mode:
    ```c
    // As gopher_job_start, but the answer goes to path (created, truncated;
    // removed again on GJ_FAILED or GJ_CANCELLED); no size cap.
    gopher_job *gopher_job_start_file(const gopher_url_t *u, const char *path, int *msg_fd);
    ```
    Progress on the status line (`Saving NAME... N KB`), then `Saved NAME (N KB)`; the page stays as it was and is not pushed to the history. Stop cancels.
  - **`h` items** (`GOPHER_ACT_WWW`): a click copies the URL (the selector after `URL:`, else the gopher URL) with `ui_clip_set_text`, and the status says `Web link copied: URL`. Replaced by opening the browser once 17.5 exists.
  - **Telnet (`8`, `T`):** a yes/no message box `Telnet to HOST:PORT?` (plus `(login: SELECTOR)` when the selector is not empty, as `programs/sh/gopher/gopher_ui.c:248` asks), then spawn `/sys/wm/term telnet HOST PORT` (`doc/user/apps/gui/term.md`: `term [command [args...]]`) the way `mdview.c`'s `start` does (own process group). `tn3270` (`T`) is still plain telnet.
  - **CSO (2) and unknown types:** status `Can't open TYPE items`.
  - **Edit > Copy Page URL:** the current page's full `gopher://` URL to the clipboard.
  - **File > Save Page As... (Ctrl+S):** the raw answer of the current page (menu lines or text as received, after `gmd_utf8`) to a file chosen with the Save dialog; disabled on the empty start page. So 17.1d keeps the raw bytes of the current page next to the parsed one (not in the history).
  - **Find:** Edit > Find... (Ctrl+F) opens `ui_find_dialog_run` (find mode) on the page and calls `ui_md_find` with the request's flags; Find Next (F3) repeats the last request; not found: status `Not found: TEXT`.

## Steps
1. `gopher_job_start_file` and its host tests in `test_gopher_job.c`: a file arrives whole (binary bytes incl. `\0`, `.\r\n` lines untouched); cancel and failure remove the file.
2. The item actions, Copy Page URL, Save Page As and Find in `gopherwin.c` (keep it under ~600 lines: if it grows past, move the item actions to `gopherwin_items.c`).
3. No board test change: every action here goes through a click or a dialog, and the battery cannot click. The file mode is covered by the host test; add to COVERAGE "Checks by hand" (against floodgap): a Veronica search, a binary download and a cancelled one, an `h` item, a telnet item, Find with Match case and Wrap, F3, Save Page As, Copy Page URL.
4. Docs: `doc/user/apps/gui/gopher.md` gets the item types and what each does, Find, Save Page As, Copy Page URL.
5. Code map in `.claude/modules/apps/gopher.md` for any new file.

## Open
- The terminal client confirms telnet on its own screen; here a message box. No further open points.
