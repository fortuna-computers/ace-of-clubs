# Plan 18.9.3: Frotz's Theme... reboots the computer

## Goal
With a story open in `frotz`, View > Theme... (menu item `M_THEME`) reboots the computer.
Find the cause, fix it, and make sure the theme dialog works in frotz.

## Decisions
frotz.md "Theme dialog reboot (18.9.3)". Reproduce first, then fix by cause. A program should
never take the whole computer down. If the kernel lets it (beyond the documented stack-overflow
limit below), fix that in this task when it is small, or open a new task in `TASKS.md` and say
so in the commit message.

## Lead (checked in the code, not yet confirmed on the board)
- `programs/wm/frotz/zui.c:173` runs `ui_theme_dialog_run` (a nested modal loop with a
  `ui_view` preview that parses and lays out Markdown) from a menu callback. The menu event
  may already be nested inside the Z-machine's input wait (`zos_input.c`), so the stack is
  deep.
- frotz has no `program_stack_size_frotz` in `kernel/main/rom.cmake` (`:30-62` list the
  others), so it gets the default 8 KB. Programs that lay out views on the main thread ask for
  32 KB (mdview, help, wiki, rss, ...: `rom.cmake:41-50`).
- `doc/internals/memory.md:49-52`: a stack overflow is not caught per process; FreeRTOS's
  check halts the chip. A halt then reboot matches the report.
- notepad (`programs/wm/notepad/notepad.c:409`) and term also have Theme... and no stack size
  either: check them too.

## Steps
1. Reproduce: `make flash`, open frotz with a story (`/sys/wm/frotz <story>`; `frotz.t` shows
   how stories are found), View > Theme.... Capture the debug USB log
   (`kernel/tools/kshell-drive.sh -l LOG` or `make monitor`). Read the panic: "stack overflow
   in task" or "Stack canary" names the task, and a backtrace names the cause.
   If the cause is not a stack overflow in frotz: stop and report to Andre with the log before
   fixing.
2. Stack overflow: set `program_stack_size_frotz` in `rom.cmake`. Measure the peak first: each
   process logs its stack use when it ends (`memory.md:51`). Temporarily set 64 KB, open the
   dialog, close frotz, read the log line. Then set peak + 50%, rounded to 4 KB, with a comment
   saying what was measured.
3. Do the same check (open Theme..., close, read the logged peak) for `notepad` and `term`. Fix
   any program at more than ~75% of its stack the same way.
4. If the reboot was something else, fix that instead and give the decision entry the real
   cause.

## Tests
- Board: add to `test/board/frotz.t` (or the file that opens frotz's window) a step that opens
  Theme... and cancels it, then checks frotz still answers. If the `.t` format cannot drive a
  menu, add the step to `COVERAGE.md` "Checks by hand" instead and say why.
- `BOARD_TEST_ARGS="frotz notepad term" make board-test`.

## Docs
`doc/internals/memory.md` only if a limit changes. frotz.md's Decisions entry gets the measured
peak.
