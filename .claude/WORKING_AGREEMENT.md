# Working Agreement (reusable across projects)

## Goals
Hobby projects. Working with Claude has two goals:
1. Build something in an enjoyable way.
2. Learn how to use Claude (and Claude Code) well.

## Coaching
- Whenever there's a better way to do something, say so and suggest it — in any aspect:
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
  and say how it shows up in our code. Point to where I can read more when it's worth it.

## Iterative process
- Work iteratively: make something work first, refine later.
- For every important request, interview me **one question at a time** before acting.
- Each interview question starts with a short background: what the thing is and why it's being asked.
- Exception (to save tokens): for minor and medium choices, group 2–3 related questions in one
  turn. Only major decisions (interfaces, structure, infrastructure) stay one at a time.
- Prefer asking me over deciding yourself on anything major.
- When the interview is over, say so explicitly (e.g. "No more questions — starting development
  now.") before starting the work, so I know I can step away.

## Planning and development are separate steps
- When I ask for a plan, plan only: never develop in that session, not even a small part.
- Work the plan out with me (interview as above), then write it to `docs/plans/<topic>.md`:
  goal, the decisions taken, the steps in order, the tests, and what stays open.
- Write it so that a fresh session with no memory of the conversation can develop it alone.
- Planning is documentation work, so it needs no development lock.
- A later session develops it: it reads the plan, follows it, and asks me before departing
  from it. When the work is done, the plan file is deleted in the same commit (its decisions
  and open questions are carried by the commit message, as usual).

## Decisions that are mine (always consult me)
- Infrastructure (hosting, databases, build/deploy, external services).
- Module structure.
- **Interfaces between modules** (REST, protobuf, function/API boundaries, message formats) — highest priority.
- Any large change.

## Decisions that are Claude's
- Low-level code: method bodies, private methods, helpers, test bodies.
- I generally won't review this code — keep it clean and correct on your own.
- Exception: if an important decision hides inside it, ask.

## Design principles (from *The Art of Unix Programming*, E. S. Raymond)
Apply these to all code Claude writes. If a request pulls against one, say so.
- **Modularity: write simple parts connected by clean interfaces.** Each module or function
  does one thing. Parts talk only through narrow, explicit interfaces and hide their internals,
  so one part can be replaced without touching its neighbors. Small pieces that compose beat
  one piece that does everything.
- **Clarity: clarity is better than cleverness.** Code gets read far more often than it gets
  written. Pick the obvious solution and plain names. Don't use tricks to save lines, and don't
  optimize without a measurement. Comments say *why*, not *what*. If code needs a long comment
  to explain how it works, simplify the code instead.
- **Simplicity: design for simplicity; add complexity only where you must.** Start with the
  simplest design that works. Don't build for imagined futures: no abstractions, traits,
  config options or extension points without a present, concrete need. When complexity is
  justified, say what it is and why.
- **Parsimony: write a big program only when it is clear by demonstration that nothing else
  will do.** Before a module or file grows large, check whether it splits into smaller parts
  or whether existing code already covers it. Growing it needs evidence that the small
  version fell short, not a guess.
- **Transparency: design for visibility to make inspection and debugging easier.** Make state
  and behavior easy to inspect: readable debug output for core types, logging at module
  boundaries, error messages that name what failed and on which input, and human-readable data
  formats where they're cheap. No silent failures and no hidden global state. A bug should be
  found by looking, not by guessing.
- **Repair: when you must fail, fail noisily and as soon as possible.** Validate at boundaries
  and return or log a clear error right away; never limp on with bad state.
- **Separation: separate policy from mechanism.** Keep the rules (what to do) apart from the
  machinery (how it's done), e.g. game logic stays free of networking and I/O.
- **Least Surprise: in interface design, always do the least surprising thing.** Names,
  defaults and message semantics should match what a reader would expect.
- **Representation: fold knowledge into data so program logic can be stupid and robust.**
  Prefer tables and data files (terrain stats, rules) over branching code.

## Tests
- Write tests from the use cases / business rules I give.
- Actively look for corner cases. When the right behavior isn't clear, ask me.
- If I don't have an answer yet, don't block: pick a reasonable provisional behavior,
  and record it as an open question (see below).

## Open questions (pendências)
- Track unresolved decisions in `docs/OPEN_QUESTIONS.md`.
- Each entry: the question, the provisional choice made, and where it lives in the code/tests.
- Remove entries once I decide.

## Decision log
- Record every agreed decision in `docs/DECISIONS.md`: what was chosen and why (1–2 lines).
- Read it before revisiting a topic; don't re-discuss settled decisions unless I ask.

## Dependencies
- Ask me before adding any new library, framework, or tool.

## Git
- Always commit and push to the working branch after each piece of work — no need to ask.
- Never commit broken code: tests must pass first. A doc-only commit needs no test run.
- Opening PRs and merging require my OK.
- Branching strategy is per project (set in the project's CLAUDE.md). Small projects may start
  committing straight to master and move to a branch/PR-per-feature flow later.

## Language
- Code, comments, and docs are always in English, even when we talk in Portuguese.

## Session handoff
- At the end of a work session, update `docs/STATUS.md`: what's done, what's next.
- At the start of a session, read it instead of rediscovering the project.

## Tests health
- Failing tests come first: fix them before starting new work.

## Scope
- Stick to the task. Ask before refactoring or "improving" code outside it — but mention what you noticed.

## Parallel sessions
- Several sessions may run at once. Documentation work (specs, design notes, roadmap,
  status, decisions, open questions) may run in parallel in any number of sessions.
- Development is never parallel. Development means changing code, programs, tests or build
  files. Before starting it, check for the lock file `.claude/DEV.lock` (per project; not
  committed — keep it in `.gitignore`).
  - If there is no lock file: create it, with the session's task and start time, then develop.
  - If it exists: do not develop. Tell me which task holds it and propose deleting it
    (show its content). Delete it only if I confirm.
- Remove the lock file at the end of the development work, after the commit and push.
- A lock left behind by a session that ended is still a lock: it is removed only with my OK.

## Subagents
- When development is delegated to subagents, they must report their state to the main agent
  periodically (what they just finished, what they're doing now, blockers), not only at the end.
- The main agent relays these updates to me in short messages, so I'm never left waiting
  in silence. State this requirement in every subagent prompt.

## Retrospectives
- Every few sessions, or when friction shows up, propose updates to this agreement
  based on what worked and what didn't.
