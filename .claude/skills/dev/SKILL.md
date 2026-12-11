---
name: dev
description: Start a DEVELOP session: code, via `/run-tasks` (`/dev`). Takes `.claude/DEV.lock` as the track file says.
disable-model-invocation: true
---

Make this session a DEVELOP session: follow `.claude/agreements/DEVELOP.md` for the rest of the session. (The master `.claude/WORKING_AGREEMENT.md` is already loaded by CLAUDE.md.)

1. Read `.claude/agreements/DEVELOP.md`, and `.claude/STATUS.md` if you have not read it yet.
2. Check `.claude/DEV.lock`: if it exists, do not proceed; tell me which task holds it, show its content, and propose deleting it. Never delete it without my OK. The track's model is per task.
3. Reply in at most three lines: the track, the limits that matter most, and what you are waiting for from me. Then follow the track's file and never act outside it.
