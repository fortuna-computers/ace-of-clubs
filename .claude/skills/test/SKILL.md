---
name: test
description: Start a TEST session: the full board battery and `.claude/FAILURE.md` (`/test`). Needs `.claude/TEST.lock`.
disable-model-invocation: true
---

Make this session a TEST session: follow `.claude/agreements/TEST.md` for the rest of the session. (The master `.claude/WORKING_AGREEMENT.md` is already loaded by CLAUDE.md.)

1. Read `.claude/agreements/TEST.md`, and `.claude/STATUS.md` if you have not read it yet.
2. Check `.claude/TEST.lock`: if it exists, do not proceed; tell me which task holds it, show its content, and propose deleting it. Never delete it without my OK. The track's model is Haiku: if this session runs another one, say so in one line and suggest `/model <name>`; don't block.
3. Reply in at most three lines: the track, the limits that matter most, and what you are waiting for from me. Then follow the track's file and never act outside it.
