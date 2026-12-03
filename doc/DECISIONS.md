# Decisions

- **2026-12-03, Design docs split per module.** `doc/design.md` keeps the overview and module index; each kernel component and app has its own file under `doc/modules/{kernel,apps}/`. Why: so a session loads only the modules it works on.
- **2026-12-03, `doc/` folder.** Kept `doc/` instead of the agreement's `docs/`. Why: avoid churn; CLAUDE.md notes the mapping.
- **2026-12-03, Branching.** Commit and push straight to `master` for now. Why: early, solo project; move to branch/PR per feature later.
- **2026-12-03, Working agreement loading.** CLAUDE.md imports `@doc/WORKING_AGREEMENT.md`. Why: keeps the agreement versioned with the project and always in context.
