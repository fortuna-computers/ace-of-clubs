---
name: agreement
description: Activate one of the four session tracks (plan, develop, test, documentation) by loading its agreement. Usage: /agreement develop
argument-hint: plan | develop | test | documentation
disable-model-invocation: true
---

Make this session a session of the track named in `$ARGUMENTS`.

1. Map the argument (case-insensitive) to its file:
   - `plan` -> `.claude/agreements/PLAN.md` (Opus)
   - `develop` -> `.claude/agreements/DEVELOP.md`
   - `test` -> `.claude/agreements/TEST.md` (Haiku)
   - `documentation` (or `doc`) -> `.claude/agreements/DOCUMENTATION.md` (Sonnet)
   With no argument or an unknown one, list the four tracks with their one-line purpose and ask which.
2. Read that file (the master `.claude/WORKING_AGREEMENT.md` is already loaded by CLAUDE.md), and `.claude/STATUS.md` if you have not read it yet.
3. Check the lock the track needs, as the files say: DEVELOP checks `.claude/TEST.lock` and `.claude/DEV.lock`; TEST needs `.claude/TEST.lock`. If a lock blocks the track, say so and show its content; never delete it without my OK.
4. If the track names a model and this session runs another one, say so in one line and suggest `/model <name>`; don't block.
5. Reply in at most three lines: the active track, the limits that matter most (e.g. "documents only", "via /run-tasks"), and what you are waiting for from me. For the rest of the session follow the track's file and never act outside it.
