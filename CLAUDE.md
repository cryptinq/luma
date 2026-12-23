# Luma

Read `SPEC.md` (never edit it) and `docs/PROGRESS.md` first. Reply to the user in French; code, comments, commits and interface in English.

## Commands
- Build: `tools/contained cmake --build build` (first: `cmake -S . -B build -G Ninja`)
- Quick tests, after each change: `python tools/verify.py --quick`
- Everything: `python tools/verify.py`, phase N: `--phase N`, Nova: `--nova`, end: `--final`
- Render: `tools/headless build/bin/luma-render --preset P --midi M --seconds 8 --out out/a.wav --report out/a.json` (`--set id=value`)
- Screenshot: `tools/headless build/bin/luma-shot --page osc --scale 1.0 --out out/a.png`, then open it
- Code questions: `graphify query "…"`; after large changes `graphify update .`. Nova's graph: `.cache/nova-graph/src`

## Conventions
- Parameters exist only in `src/params/Registry.cpp`. An identifier is never renamed nor reused.
- `src/core` and `src/engine` do not include JUCE. Audio thread: `.claude/rules/audio-thread.md`.
- No threshold is relaxed, no test is removed or skipped. A fixed bug leaves a test.
- Choices go to `docs/DECISIONS.md`, what depends on the user to `docs/POUR_MOI.md`.
- One branch per phase, merged when green, tag `phase-N`.

## Pitfalls
- Heavy commands go through `tools/contained`, one at a time: systemd-oomd has killed the terminal before.
- GUI programs go through `tools/headless`, never on the user's screen.
- Nova is read-only. Do not run anything on it while another Claude session is working there.
- The repository is public: CI is free, and everything that is pushed can be read by anyone. Push to `main` only at the end of a phase.
- JUCE's `ArgumentList` only reads `--a=b`: the tools use `tools/common/Args.h`.
