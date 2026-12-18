---
name: unattended
description: Watch the unattended dev queue: every 5 minutes, a table of the queued items and their status (`/unattended`; `/unattended check` shows it once).
disable-model-invocation: true
model: haiku
---

Read-only: this skill never edits files, commits, or touches the queue, its locks or the board. It belongs to no track.

1. Run `.claude/skills/unattended/status.sh` (one Bash call, nothing else to read). It prints the queue's state and a Markdown table built from `.claude/queue-logs/driver.log`, `.claude/QUEUE_REPORT.md` and `.claude/NEXT.txt` (see `.claude/UNATTENDED_QUEUE.md`).
2. Reply with its output as is, and nothing more: no summary or comment, so each check stays cheap. Add one line only if an item turned skipped, failed or ended since the last check: "<item> needs you: see QUEUE_REPORT.md".
3. Arguments:
   - none: after the table, start the 5-minute repeat with the `loop` skill, args `5m /unattended check`, then say once: "Checking every 5 minutes; it stops when the queue ends."
   - `check`: only steps 1 and 2 (this is what the loop runs).
4. When the state line says `finished`, `STOPPED` or `not running`, stop the repeat after showing the table: find the job whose prompt is `/unattended check` with `CronList` and delete it with `CronDelete`. Then say: "Queue over: read `.claude/QUEUE_REPORT.md`."
