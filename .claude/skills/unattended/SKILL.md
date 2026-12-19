---
name: unattended
description: Show the unattended dev queue's current state: a table of the queued items and their status (`/unattended`). Prints once and quits.
disable-model-invocation: true
model: haiku
---

Read-only: this skill never edits files, commits, or touches the queue, its locks or the board. It belongs to no track.

1. Run `.claude/skills/unattended/status.sh` (one Bash call, nothing else to read). It prints the queue's state and a Markdown table built from `.claude/queue-logs/driver.log`, `.claude/QUEUE_REPORT.md` and `.claude/NEXT.txt` (see `.claude/UNATTENDED_QUEUE.md`).
2. Reply with its output as is, and nothing more: no summary, no comment, no repeat.
