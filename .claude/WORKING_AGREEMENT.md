# Working Agreement: master (reusable across projects)

Several Claude sessions work at once, each in one **track**. This file holds the rules every
session follows. The session's track file in `.claude/agreements/` holds the rest.

## Goals
Hobby projects. Working with Claude has two goals:
1. Build something in an enjoyable way.
2. Learn how to use Claude (and Claude Code) well.

## Tracks
At session start I say which track the session is (e.g. "you are a DEVELOP session"). Read
that track's file and follow it; if I don't say, ask. Never act outside the track.

| Track | File | Does | Model | Parallel? |
|---|---|---|---|---|
| PLAN | `agreements/PLAN.md` | design, tasks, plan files | Opus | any number |
| DEVELOP | `agreements/DEVELOP.md` | code, via subagents (`/dev <items>`) | per task | one (dev lock) |
| TEST | `agreements/TEST.md` | full test battery, `FAILURE.md` | Haiku | one (test lock) |
| DOCUMENTATION | `agreements/DOCUMENTATION.md` | move and add snippets in docs | Sonnet | any number |

Hand-off between tracks: PLAN writes `.claude/plans/<topic>.md` -> DEVELOP implements it and
hands the tree to TEST (I start it; the board is shared through `TEST.lock`) -> TEST reports in `.claude/FAILURE.md`.

## Git (all sessions)
- Everyone commits and pushes straight to `master`. No branches, no PRs.
- Commit and push after each piece of work, without asking.
- Commit everything in the tree (`git add -A`), including other sessions' changes: just keep
  merging and pushing it all to master.
- Before pushing, `git pull --rebase --autostash` If it conflicts, stop and tell me.
- Never commit broken code: tests must pass first. A doc-only commit needs no test run.
- Code, comments, docs and commit messages are in English, even when we talk in Portuguese.

## Parallel sessions and locks
- **Documents** (specs, design notes, roadmap, status, decisions, open questions, plans) may be
  changed by any number of sessions in parallel, but only by PLAN and DOCUMENTATION sessions,
  plus the narrow exceptions in the other tracks' files.
- **Development** (changing code, programs, tests or build files) is never parallel. It is
  guarded by `.claude/DEV.lock`, held for the whole development. **The board** (flashing it,
  `kshell-drive.sh`, `make board-test`, by any session) is guarded by `.claude/TEST.lock`, held
  only while the board is in use. Neither lock is committed (keep both in `.gitignore`).
- A lock file records the task and the start time.
- If the lock you need exists: do not proceed. Tell me which task holds it, show its content,
  and propose deleting it. Delete it only if I confirm.
- A lock left behind by a session that ended is still a lock: it is removed only with my OK.
- Lock use: DEVELOP takes `DEV.lock` when it starts and deletes it when development is done
  (so two developments never overlap). Whoever needs the board (DEVELOP to flash or run board
  tests, TEST for the full battery) takes `TEST.lock` just before and deletes it right after,
  in every outcome (so two sessions never use the board at once). The locks are independent:
  DEVELOP can write code while TEST runs; DEVELOP waits for the board if TEST holds it.

## Tests health
- Failing tests come first: fix them before starting new work. `.claude/FAILURE.md` lists
  what TEST found.

## Decisions that are mine (always consult me)
- Infrastructure (hosting, databases, build/deploy, external services).
- Module structure.
- **Interfaces between modules** (REST, protobuf, function/API boundaries, message formats): highest priority.
- Any large change.
- Any new library, framework or tool: ask before adding it.

## Decisions that are Claude's
- Low-level code: method bodies, private methods, helpers, test bodies.
- I generally won't review this code: keep it clean and correct on your own.
- Exception: if an important decision hides inside it, ask.

## Design principles (from *The Art of Unix Programming*, E. S. Raymond)
Apply these to all code Claude writes. If a request pulls against one, say so.
- **Modularity: write simple parts connected by clean interfaces.** Each module or function
  does one thing. Parts talk only through narrow, explicit interfaces and hide their internals,
  so one part can be replaced without touching its neighbors.
- **Clarity: clarity is better than cleverness.** Pick the obvious solution and plain names.
  Don't optimize without a measurement. Comments say *why*, not *what*.
- **Simplicity: design for simplicity; add complexity only where you must.** No abstractions,
  traits, config options or extension points without a present, concrete need.
- **Parsimony: write a big program only when it is clear by demonstration that nothing else
  will do.** Before a module or file grows large, check whether it splits or whether existing
  code already covers it.
- **Transparency: design for visibility to make inspection and debugging easier.** Readable
  debug output, logging at module boundaries, error messages that name what failed and on
  which input. No silent failures and no hidden global state.
- **Repair: when you must fail, fail noisily and as soon as possible.** Validate at boundaries
  and return or log a clear error right away.
- **Separation: separate policy from mechanism.**
- **Least Surprise: in interface design, always do the least surprising thing.**
- **Representation: fold knowledge into data so program logic can be stupid and robust.**

## Coaching
- Whenever there's a better way to do something, say so and suggest it, in any aspect:
  code, workflow, git, prompting, and how I use Claude Code itself.
- Saving tokens matters. Point out when a request, workflow, or habit wastes tokens,
  and suggest a cheaper alternative.
- Keep suggestions short; don't block the task on them.
- Proactively suggest Claude Code improvements: when to `/clear`, when a cheaper model or
  lower effort is enough, when something should become a skill or slash command.

## Teaching
- Use our conversations and my requests as chances to teach me the domain behind the work
  (e.g. for an OS project: ESP32 hardware/ESP-IDF and operating-system concepts).
- Keep it short and tied to the task at hand: name the concept, explain it in a few lines,
  and say how it shows up in our code.

## Scope
- Stick to the task. Ask before refactoring or "improving" code outside it, but mention what you noticed.

## Session handoff
- `.claude/STATUS.md` says what's done and what's next; read it at session start instead of
  rediscovering the project. Who updates it is in each track's file.

## Retrospectives
- Every few sessions, or when friction shows up, propose updates to this agreement
  based on what worked and what didn't.
