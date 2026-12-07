---
name: run-tasks
description: Develop a queue of planned tasks sequentially, one subagent per task, each in a cold context. Usage: /run-tasks 8.10@opus "fix the ping timeout"@haiku 8.12 --model sonnet --full-after #2,last
argument-hint: <items in order: task numbers or "quoted instructions", each optionally suffixed @model> [--model <model>] [--full-after <items>]
disable-model-invocation: true
---

Run the items in `$ARGUMENTS` sequentially, one subagent per item, in the order given.

## Arguments

- Items, in execution order. An item is either a task number (e.g. `8.10`, developed from its plan file) or an instruction in double quotes (e.g. `"fix the ping timeout in nc"`, developed from the instruction alone, with no plan file). Example: `/run-tasks 8.10 "fix the ping timeout" 8.12`.
- Optional model per item: a suffix `@<model>` right after the item (`8.10@opus`, `"fix it"@haiku`), where `<model>` is one of `sonnet`, `opus`, `haiku`, `fable`. It is the model of the agent that develops that item.
- Optional `--model <model>`: the default for items without a suffix. With neither suffix nor `--model`, the item's model is **auto**: you pick it (see "Choosing the model"). An unknown model name: stop and ask.
- Optional `--full-after <i1,i2,...>`: the items whose agent runs the full board battery before committing. Name an item by its task number, by its position as `#N` (1-based, e.g. `#2` is the second item), or `last`. Every other item runs only the battery files its change touches (plus host `make test`). Example: `--full-after 8.10,#2,last`.
- With no `--full-after`, no item runs the full battery. In that case, say so in the final summary so I can run it myself.
- If a `--full-after` entry matches no item, stop and ask.

## Queue rules

- Spawn one general-purpose agent at a time, passing the item's model (explicit or auto-chosen) in the Agent tool's `model` parameter. Wait for it to finish and read its report before spawning the next. Never run two in parallel (development is never parallel).
- Before starting, find the plan file of each task-number item (`.claude/TASKS.md` annotates the task with `.claude/plans/<topic>.md`). If any task number has no plan file, say which and stop. Instruction items need no plan file.
- Escalation (auto items only; an explicit model is never changed): if the agent is in trouble, as defined under "Choosing the model", escalate once per rung of the ladder instead of stopping. Otherwise a failure follows the next rule.
- Stop the whole queue on the first failure that is not escalated: a push error, a question the agent could not resolve from the plan, or trouble on the top of the ladder. Show me the agent's report and wait.
- Do not do the development yourself, and do not answer an agent's design question on my behalf: relay it to me.
- When all are done, give me one summary: per item, the model used (and the escalations, with why), the commit hash, test result (limited or full), and the decisions and open questions it recorded. Remind me that `/wrapup` in a fresh session does the `Docs:` commit.

## Choosing the model (auto items)

Pick by reading the plan (or the instruction), not by guessing from the title. Ladder, cheapest first: `haiku` < `sonnet` < `opus`. Auto never uses `fable`, neither as a first pick nor by escalation; only an explicit `@fable` or `--model fable` does.
- `haiku`: mechanical, narrow changes (rename, doc-only, one small file, a clear fix with its test named).
- `sonnet`: the default for ordinary tasks: a new program or command, a module change with a clear plan.
- `opus`: kernel work with concurrency, memory, the loader, the ABI, or a plan touching many modules.
Say the chosen model and one line of why before spawning.

Trouble means the agent reports it could not finish for a reason other than a design question: tests still failing after its own attempts to fix them, it gave up or looped, or the change does not build. A design question is never trouble: relay it to me, as always.

To escalate: read the report and `git status`. The previous agent may have left an uncommitted partial change and `.claude/DEV.lock`. Do not discard it. Spawn the next rung with the same prompt plus a short note: what the previous model tried, what failed, and that the working tree holds its partial work (continue from it or start clean, its call; the DEV.lock is the previous agent's, so it takes over instead of stopping). Tell me in one line that you escalated and why.

## Prompt for each agent

For a task-number item use the first block; for an instruction item use the second. Fill in `<TASK>`, `<PLAN>`, `<INSTRUCTION>` and `<FULL>`. `<FULL>` is "After they pass, run the full battery once, right before committing." for tasks in `--full-after`, and "Do not run the full battery; I run it later." for the others.

Task-number item, steps 1-2:

> You are developing task <TASK> of the Ace of Clubs project.
> 1. Read CLAUDE.md, .claude/STATUS.md, and the plan <PLAN>. Read only the module files the plan names.
> 2. Follow the plan. Do not depart from it. If you hit a decision the plan does not settle (interfaces, module structure, anything large), do not guess: stop and report the question.

Instruction item, steps 1-2:

> You are working on the Ace of Clubs project. Your instruction: <INSTRUCTION>
> 1. Read CLAUDE.md and .claude/STATUS.md, then only the module files relevant to the instruction.
> 2. Do what the instruction says and nothing more. If it needs a decision that is mine (interfaces between modules, module structure, any large change) or is ambiguous, do not guess: stop and report the question.

Steps 3-6, the same for both:

> 3. Take .claude/DEV.lock before changing code (stop and report if it already exists, unless this prompt says the previous agent left it for you). Remove it after the push.
> 4. Run only the board tests the change touches (`BOARD_TEST_ARGS="<names>" make board-test`) and host `make test`. <FULL>
> 5. Never commit broken code: the tests you ran must pass. Commit and push to master, with `Decisions:` and `Open questions:` sections in the message body. For a task-number item, delete the plan file in the same commit and update the task's annotation in .claude/TASKS.md as CLAUDE.md describes. Do not edit other .claude/ docs; /wrapup does that later.
> 6. Report back in under 15 lines: commit hash, tests run (limited or full) and result, decisions, open questions, anything surprising.
