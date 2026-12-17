# 17.2c3: `ftpwin`: remote operations, drag and drop, folders

## Goal
The rest of `ftpwin`: New Folder, Rename and Delete on the remote pane; drag and drop between the panes; transfers of whole folders (recursive get and put) through the 17.2c2 queue.

Needs 17.2c2.

## Decisions
- `.claude/modules/apps/ftp.md`, entry "FTP (17.2)": remote New Folder/Rename/Delete, the local pane only navigates and uploads, drag and drop between the panes, folder transfers.
- **Remote operations:** File menu (New Folder Ctrl+Shift+N, Rename F2, Delete Del) and the remote list's context menu (`UI_CONTEXT`): New Folder asks a name (`ui_input_box`), FJ_MKDIR; Rename asks the new name pre-filled, FJ_RENAME (same folder; a `/` in the name is refused); Delete asks `Delete N items?` (Yes/No), then FJ_DELETE for files and a recursive delete for folders (list, delete the files, recurse, FJ_RMDIR; driven by the UI thread through the queue, so Stop works). Each refreshes the listing after. Greyed when not connected, during a transfer, or on `..`.
- **Drag and drop** (library: `sdk/ui/ui.h` "Drag and drop (task 9.9a)", `:693`; Files' use is the model, `programs/wm/files/files.c`): both lists are sources (UI_DRAG_BEGIN accepts when the selection has no `..`) and targets (UI_DRAG_OVER: effect COPY when the source is the other list, else NONE; dropping on a folder row targets that folder, elsewhere the pane's current folder, `ui_list` drop row outlined). UI_DROP queues the same work as the buttons. Always a copy: there is no move across the link.
- **Folders in the queue:** a selected folder expands, before the transfers start, into its files (download: FJ_LIST requests walked depth-first by the UI thread; upload: `opendir` locally) and the folders to create (download: `mkdir` locally; upload: FJ_MKDIR, a 550 because it exists is not an error). The expansion shows `Scanning NAME... N files` and is stopped by Stop. Links on the server are not followed (skipped and counted: `2 links skipped`). Depth limit 16 (the 16 fds per process, STATUS "Seen, not fixed": local `opendir` is closed before descending).
- The overwrite question (17.2c2) for folders: a folder that exists is merged; files inside ask as before, with a fourth answer `Yes to all` only if `ui_message_box` already supports custom buttons (check; otherwise Yes/No/Cancel per file, and note "Yes to all" as open).
- The 17.2c2 rule "remote browsing refused during a transfer" also covers scanning.

## Steps
1. `ftp_queue`: a folder-expansion state (stack of pending folders, per direction) with host tests: a tree of 3 levels expands to the right mkdir/transfer order; depth 17 refused with a message; links skipped and counted.
2. FJ_MKDIR, FJ_RMDIR, FJ_DELETE, FJ_RENAME in `ftp_job.c` (most are one library call); extend `test_ftp_job.c` for one of each and a failure (550 -> FAILED with the server text).
3. `ftpwin.c`: menus, context menu, dialogs, recursive delete, drag sources and targets, folder expansion.
4. Board test: extend `test/board/ftpwin.t` if 17.2c2 found a way to drive the window (mkdir, rename, delete checked in the server's ROOT; a folder download checked with `diff -r` or `ls -R`); otherwise hand checks in COVERAGE: drag both ways, drop on a folder row, a folder tree both ways, delete a folder, rename, Stop during a scan.
5. Docs: `doc/user/apps/gui/ftp.md` gets the operations, drag and drop, folders and their limits (depth 16, links skipped).
6. Code map in `.claude/modules/apps/ftp.md`.

## Open
Nothing new beyond "Yes to all" if the message box lacks custom buttons.
