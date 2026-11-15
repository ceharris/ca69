# ca69

Cross-assembler (`ca69`) and linker (`ld69`) for the Motorola 6809 and
Hitachi 6309, using ca65 syntax and an ld65-style linker. C11, CMake, ctest.

The design and milestones are in `docs/PLAN.md`. Read it before making design
changes, and keep it current when decisions are made or revised.

## Project memory

This project is worked on from more than one workstation through a shared git
repository. Keep **all** project knowledge in this repository, never in
Claude's per-machine memory directory:

- design decisions and their rationale → `docs/PLAN.md`
- working conventions and preferences for this project → this file

## Reference material

- lwtools 4.23 (`lwasm`/`lwlink`) may be present at `../lwtools-4.23`. Use it
  only as a reference and to regenerate golden test files; the build and the
  regular test suite must not depend on it.
