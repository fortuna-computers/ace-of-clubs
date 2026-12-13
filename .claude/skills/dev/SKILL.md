---
name: dev
description: Start a DEVELOP session (no items), or run a queue of planned tasks and instructions through subagents (items), one subagent per item, each in a cold context; manages DEV.lock and TEST.lock. Usage: /dev 8.10@opus "fix the ping timeout"@haiku 8.12 --model sonnet
argument-hint: "[<items in order: task numbers or \"quoted instructions\", each optionally suffixed @model>] [--model <model>]"
disable-model-invocation: true
---

## Without items: start a DEVELOP session

If `$ARGUMENTS` is empty, make this session a DEVELOP session: changing code, programs, tests and build files. Follow this section (and the queue rules below, when I give items) for the rest of the session and never act outside it. Never parallel. (The master `.claude/WORKING_AGREEMENT.md` is already loaded by CLAUDE.md.)

1. Read `.claude/STATUS.md` if you have not read it yet, and `.claude/FAILURE.md`: failures listed there come before new work, unless I say otherwise.
2. Check `.claude/DEV.lock`: if it exists, do not proceed; tell me which task holds it, show its content, and propose deleting it. Never delete it without my OK (a lock left by a session that ended is still a lock). The track's model is per task.
3. Reply in at most three lines: the track, the limits that matter most, and what you are waiting for from me.

### DEVELOP rules (also for the queue below)

- **Input**: only a pre-planned task (a plan file in `.claude/plans/`) or a clear instruction of what to do. If neither exists, stop and tell me to plan it in a PLAN session (`/planning`).
- **Subagents do the work**, one per item, through this skill with items (`/dev 8.10 "fix the ping timeout"@haiku`). The main session coordinates and reports; it does not develop itself. Unless I name a model, Claude chooses one per item (the auto ladder below).
- **Design changes need my OK.** If the work reveals something the plan doesn't settle or a change of design (interfaces, structure, anything large), the agent stops and reports the question; the main session relays it to me. Never decide it on my behalf.
- **Reporting**: subagents report their state periodically (what they just finished, what they're doing, blockers), not only at the end; the main session relays it to me in short messages.
- **Locks** (files recording the task and start time; never committed, they're in `.gitignore`): `.claude/DEV.lock` is held for the whole development, so two developments never overlap. `.claude/TEST.lock` guards the board and is held only while it is in use: flashing, `kshell-drive.sh`, `make board-test`; delete it right after, in every outcome (also on a failure or timeout). If `TEST.lock` exists, TEST (or another session) is using the board: keep working on code and host tests, wait, or ask me; never delete it without my OK. Host `make test` needs no lock.
- **Tests**: a minimal set only: host `make test` and the board test files the change touches (`BOARD_TEST_ARGS="poll ipc" make board-test`; names are the `test/board/*.t` files). The full battery (~4 min) is the TEST track's job. Never commit broken code: the tests that were run must pass.
- **Commit**: commit and push to master. The message body has `Decisions:` and `Open questions:` sections listing what was settled or left open (the conversation is gone after `/clear`). Delete the task's plan file in the same commit and update its annotation in `TASKS.md`. Update the `doc/` pages (API headers, programs, apps, internals) the change adds or affects, following `.claude/DOCUMENTATION.md`, in the same commit. Don't edit other `.claude/` docs, except adding the task's files to the module's Code map (the module file named in the plan); a DOCUMENTATION session (`/wrapup`) does the rest, as a separate `Docs:` commit.

## With items: run a development queue

Run the items in `$ARGUMENTS` sequentially, one subagent per item (or per `+` group), in the order given.

### Arguments

- Items, in execution order. An item is either a task number (e.g. `8.10`, developed from its plan file) or an instruction in double quotes (e.g. `"fix the ping timeout in nc"`, developed from the instruction alone, with no plan file). Example: `/dev 8.10 "fix the ping timeout" 8.12`.
- Consecutive task numbers that share one plan file can be joined with `+` (e.g. `/dev 9.2.2+9.2.3 9.2.4`).
- Optional model per item: a suffix `@<model>` right after the item (`8.10@opus`, `"fix it"@haiku`), where `<model>` is one of `sonnet`, `opus`, `haiku`, `fable`. It is the model of the agent that develops that item.
- Optional `--model <model>`: the default for items without a suffix. With neither suffix nor `--model`, the item's model is **auto**: you pick it (see "Choosing the model"). An unknown model name: stop and ask.

### Queue rules

- Locks (see "DEVELOP rules" above): before spawning the first agent, take `.claude/DEV.lock` yourself (task list and start time). If it already exists, stop, show me its content and propose deleting it. The agents do not touch the lock. After the last agent has pushed, delete `.claude/DEV.lock`. `.claude/TEST.lock` guards the board: the agents take it only while flashing or running board tests and delete it right after (see "DEVELOP rules" above). If the queue stops on a failure, leave `DEV.lock` in place and tell me.
- One subagent per item, except that task numbers joined with `+` go to one agent. It develops them in order, makes one commit per task, and deletes the shared plan file in the last commit. Report, push and escalation rules apply to the whole batch. Before starting, check that every task in a `+` group is annotated with the same plan file in TASKS.md; if not, say so and stop.
- Spawn one general-purpose agent at a time, passing the item's model (explicit or auto-chosen) in the Agent tool's `model` parameter. Wait for it to finish and read its report before spawning the next. Never run two in parallel (development is never parallel).
- Before starting, find the plan file of each task-number item (`TASKS.md` annotates the task with `.claude/plans/<topic>.md`). If any task number has no plan file, say which and stop. Instruction items need no plan file.
- If an agent stops because of the 5-hour usage limit (HTTP 429), it is not trouble and not a reason to escalate: resume the same agent with SendMessage once the limit resets, and tell the user.
- Escalation (auto items only; an explicit model is never changed): if the agent is in trouble, as defined under "Choosing the model", escalate once per rung of the ladder instead of stopping. Otherwise a failure follows the next rule.
- Stop the whole queue on the first failure that is not escalated: a push error, a question the agent could not resolve from the plan, or trouble on the top of the ladder. Show me the agent's report and wait.
- Before starting a queue, ask the user whether anything outside the repo that the plans depend on (e.g. the graphics card's firmware) is ready; do not start if a plan's "Needs" section lists something unconfirmed.
- While waiting for an agent, do not post status messages. Message the user only when an agent reports a result or a decision is needed; the harness's completion notices that repeat an already relayed report need no reply.
- Do not do the development yourself, and do not answer an agent's design question on my behalf: relay it to me.
- **Phone notification**: when the queue ends or stops waiting for me, call `PushNotification` (load it with ToolSearch `select:PushNotification` if its schema is not available) with a one-line message: all items done and pushed, or stopped (failure, design question, lock) and why. Send it right before the final summary or relay. If the tool is unavailable or fails, say so in one line and carry on.
- When all are done, give me one summary: per item, the model used (and the escalations, with why), the commit hash, minimal test result, and the decisions and open questions it recorded. Say that no `TEST.lock` is left, so a TEST session can run the full battery, and that a DOCUMENTATION session (`/wrapup`) does the `Docs:` commit.

### Choosing the model (auto items)

Pick by reading the plan (or the instruction), not by guessing from the title. Ladder, cheapest first: `haiku` < `sonnet` < `opus`. Auto never uses `fable`, neither as a first pick nor by escalation; only an explicit `@fable` or `--model fable` does.
- `haiku`: mechanical, narrow changes (rename, doc-only, one small file, a clear fix with its test named).
- `sonnet`: the default for ordinary tasks: a new program or command, a module change with a clear plan.
- `opus`: reserve it for work that needs it: concurrency, memory, the loader, the ABI, or a protocol change across modules. A large plan on well-understood code is `sonnet`, not `opus`.
Say the chosen model and one line of why before spawning.

Trouble means the agent reports it could not finish for a reason other than a design question: tests still failing after its own attempts to fix them, it gave up or looped, or the change does not build. A design question is never trouble: relay it to me, as always.

To escalate: read the report and `git status`. The previous agent may have left an uncommitted partial change. Do not discard it. Spawn the next rung with the same prompt plus a short note: what the previous model tried, what failed, and that the working tree holds its partial work (continue from it or start clean, its call). Tell me in one line that you escalated and why.

### Prompt for each agent

For a task-number item use the first block; for an instruction item use the second. Fill in `<TASK>` (one task, or several for a `+` group), `<PLAN>` and `<INSTRUCTION>`.

Task-number item, steps 1-2:

> You are developing task <TASK> of the Ace of Clubs project. If several tasks are listed, do them in order, one commit each.
> 1. Read CLAUDE.md, .claude/STATUS.md, and the plan <PLAN>. Read only the module files the plan names. If a module file has a **Code map**, read it first and open only the source files the plan needs.
> 2. Follow the plan. Do not depart from it. If you hit a decision the plan does not settle (interfaces, module structure, anything large), do not guess: stop and report the question.

Instruction item, steps 1-2:

> You are working on the Ace of Clubs project. Your instruction: <INSTRUCTION>
> 1. Read CLAUDE.md and .claude/STATUS.md, then only the module files relevant to the instruction.
> 2. Do what the instruction says and nothing more. If it needs a decision that is mine (interfaces between modules, module structure, any large change) or is ambiguous, do not guess: stop and report the question.

Steps 3-6, the same for both:

> 3. The queue already holds `.claude/DEV.lock`; do not take or remove it. Take `.claude/TEST.lock` (task, time) only around flashing, `kshell-drive.sh` and `make board-test`, and delete it right after, in every outcome. If it exists, a TEST session is using the board: keep to code and host tests, wait, or report the block; never delete it.
> 4. Iterate with host `make test` and `kernel/tools/kshell-drive.sh` (quick commands over the debug USB port), not with `make board-test`. Run the board test files the change touches (`BOARD_TEST_ARGS="<names>" make board-test`) once when the change is done, and again only after a fix for a failure they found: aim for at most 2-3 `board-test` runs per task. Never the full battery: a TEST session runs it.
> 5. Update the `doc/` pages your change adds or affects (API headers, programs, apps, internals), following `.claude/DOCUMENTATION.md`, in the same commit. Never commit broken code: the tests you ran must pass. Commit and push to master, with `Decisions:` and `Open questions:` sections in the message body. For a task-number item, delete the plan file in the same commit and update the task's annotation in TASKS.md as CLAUDE.md describes. Do not edit other .claude/ docs; a DOCUMENTATION session does that later.
> 6. While working, report your state to me periodically in one line (what you finished, what you are doing, blockers); the main session relays it to the user. At the end, report in under 15 lines: commit hash, tests run and result, decisions, open questions, anything surprising.
