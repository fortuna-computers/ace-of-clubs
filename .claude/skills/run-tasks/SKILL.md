---
name: run-tasks
description: Develop a queue of planned tasks sequentially, one subagent per task, each in a cold context. Usage: /run-tasks 8.10 "fix the ping timeout" 8.12 --full-after #2,last
argument-hint: <items in order: task numbers or "quoted instructions"> [--full-after <items>]
disable-model-invocation: true
---

Run the items in `$ARGUMENTS` sequentially, one subagent per item, in the order given.

## Arguments

- Items, in execution order. An item is either a task number (e.g. `8.10`, developed from its plan file) or an instruction in double quotes (e.g. `"fix the ping timeout in nc"`, developed from the instruction alone, with no plan file). Example: `/run-tasks 8.10 "fix the ping timeout" 8.12`.
- Optional `--full-after <i1,i2,...>`: the items whose agent runs the full board battery before committing. Name an item by its task number, by its position as `#N` (1-based, e.g. `#2` is the second item), or `last`. Every other item runs only the battery files its change touches (plus host `make test`). Example: `--full-after 8.10,#2,last`.
- With no `--full-after`, no item runs the full battery. In that case, say so in the final summary so I can run it myself.
- If a `--full-after` entry matches no item, stop and ask.

## Queue rules

- Spawn one general-purpose agent at a time. Wait for it to finish and read its report before spawning the next. Never run two in parallel (development is never parallel).
- Before starting, find the plan file of each task-number item (`.claude/TASKS.md` annotates the task with `.claude/plans/<topic>.md`). If any task number has no plan file, say which and stop. Instruction items need no plan file.
- Stop the whole queue on the first failure: failing tests, a push error, or a question the agent could not resolve from the plan. Show me the agent's report and wait.
- Do not do the development yourself, and do not answer an agent's design question on my behalf: relay it to me.
- When all are done, give me one summary: per item, the commit hash, test result (limited or full), and the decisions and open questions it recorded. Remind me that `/wrapup` in a fresh session does the `Docs:` commit.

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

> 3. Take .claude/DEV.lock before changing code (stop and report if it already exists). Remove it after the push.
> 4. Run only the board tests the change touches (`BOARD_TEST_ARGS="<names>" make board-test`) and host `make test`. <FULL>
> 5. Never commit broken code: the tests you ran must pass. Commit and push to master, with `Decisions:` and `Open questions:` sections in the message body. For a task-number item, delete the plan file in the same commit and update the task's annotation in .claude/TASKS.md as CLAUDE.md describes. Do not edit other .claude/ docs; /wrapup does that later.
> 6. Report back in under 15 lines: commit hash, tests run (limited or full) and result, decisions, open questions, anything surprising.
