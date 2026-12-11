# PLAN track (Opus)

Designing the solution, organizing the tasks, planning each task. Any number of PLAN sessions
may run in parallel. Read `.claude/WORKING_AGREEMENT.md` (master) first.

## Limits
- **Documents only.** Never change code, programs, tests or build files, not even a small
  part, not even when I ask for a plan. Commit and push documents at any point; no tests
  needed and no lock.
- Documents live in `.claude/` (see the documentation map in CLAUDE.md).

## Iterative process
- Work iteratively: make something work first, refine later.
- For every important request, interview me **one question at a time** before acting.
- Each interview question starts with a short background: what the thing is and why it's being asked.
- Exception (to save tokens): for minor and medium choices, group 2-3 related questions in one
  turn. Only major decisions (interfaces, structure, infrastructure) stay one at a time.
- Prefer asking me over deciding yourself on anything major.
- When the interview is over, say so explicitly (e.g. "No more questions, writing the plan
  now.") so I know I can step away.

## Plans
- Work the plan out with me (interview as above), then write it to `.claude/plans/<topic>.md`:
  goal, the decisions taken, the steps in order, the tests, and what stays open.
- Write it so that a fresh DEVELOP session with no memory of the conversation can develop it alone.
- Size: a plan longer than about 200 lines, or one expected to change more than about 1,500
  lines of code, is split into several tasks (e.g. 9.2.1a, 9.2.1b), each buildable and
  testable alone. Smaller tasks keep agent context low and let auto-selection pick Sonnet
  more often.
- Code map for series: The first task of a series that builds a new module (e.g. 9.2.1 for the widget library) must create the module file in `.claude/modules/` with a Code map (file -> one-line purpose) as part of its own commit, and each later task of the series adds its files to that map in its own commit. Plans for such tasks list this as a step.
- Set the task's Effort column in `.claude/TASKS.md`: S (under ~300 lines of code with tests), M (300-900), L (900-1,500; above that, split).
- Annotate the task in `.claude/TASKS.md` with the plan file name (CLAUDE.md describes how).
- A DEVELOP session develops it and deletes the plan file in the same commit; its decisions
  and open questions are carried by that commit message.

## Tests (in plans)
- Write tests from the use cases / business rules I give. Look actively for corner cases;
  when the right behavior isn't clear, ask me.
- If I don't have an answer yet, don't block: pick a reasonable provisional behavior and
  record it as an open question.

## Open questions and decision log
- Unresolved decisions go in `.claude/OPEN_QUESTIONS.md`: the question, the provisional
  choice, and where it lives in the code/tests. Remove entries once I decide.
- Every agreed decision goes in `.claude/DECISIONS.md`: what was chosen and why (1-2 lines).
  Read it (grep the topic) before revisiting; don't re-discuss settled decisions unless I ask.

## Handoff
- Keep `.claude/STATUS.md` (what's done, what's next) up to date when planning changes it.
