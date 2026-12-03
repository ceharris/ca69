# ca69

Cross-assembler (`ca69`) and linker (`ld69`) for the Motorola 6809 and
Hitachi 6309, using ca65 syntax and an ld65-style linker. C11, CMake, ctest.

The design and milestones are in `docs/PLAN.md`. Read it before making design
changes, and keep it current when decisions are made or revised. When
resuming work, start from its "Current status" section (what has merged and
which task is next), and update that section whenever a PR merges.

## Project memory

This project is worked on from more than one workstation through a shared git
repository. Keep **all** project knowledge in this repository, never in
Claude's per-machine memory directory:

- design decisions and their rationale → `docs/PLAN.md`
- working conventions and preferences for this project → this file

## Workflow

- All work reaches `main` through a pull request on GitHub
  (`ceharris/ca69`); never commit directly to `main`. Use `gh` for PRs.
- Exception: changes to project memory files (`CLAUDE.md`, `docs/PLAN.md`,
  `tests/golden/README.md`, and similar notes) may be committed directly to
  `main` when no open PR is a natural home for them. If one is, include them
  in it.
- Stacked PRs (one based on another PR's branch) are merged into that branch,
  not `main`, unless the base branch is deleted first. Before a stacked PR is
  merged, retarget it with `gh pr edit <n> --base main` once its base PR has
  merged. Prefer not stacking when the work can wait.
- "PR reviewed with comments" means the user has finished reviewing a PR
  without merging it, and left review comments on it, at the top level or
  inline on the code. Read both kinds: `gh pr view <n> --comments` shows
  top-level comments and reviews; inline comments need
  `gh api repos/ceharris/ca69/pulls/<n>/comments`. If the review is
  still pending (not submitted), don't read its draft comments another
  way: tell the user they forgot to submit it, and wait.
- Each PR is a unit sized for review by a human: one coherent change,
  typically a few hundred lines of non-test code. Milestones larger than that
  are split into several tasks, each its own PR (e.g. milestone 1 might be
  scanner and expressions, then 6809 encoding, then 6309 extensions).
- "PR" followed by a number always means a GitHub PR/issue identifier
  ("PR #6", "#6"). To number the units of work within a milestone, call
  them **tasks**: "Milestone 1, Task 3" in PR titles, descriptions,
  `PLAN.md` and similar text. Unnumbered references such as "a later PR"
  or "a later task" are both fine.
- Within a PR, prefer logical commits, but the PR is reviewed as a whole:
  commits needn't each build and pass tests on their own, and fixes (e.g.
  for CI) go in as ordinary new commits rather than rewriting the branch's
  history.
- Branch names describe the unit of work, e.g. `milestone-0`,
  `m1-expressions`.
- CI (`.github/workflows/ci.yml`) builds with `-DCA69_WERROR=ON` and runs
  ctest on Linux (GCC, Clang, Clang with ASan/UBSan; ARM64 runners, which
  cost less than x64) for every PR and push to `main`; it must pass before
  a PR is merged. A PR or push that changes only Markdown files (docs and
  project notes) and the user's manual (`docs/manual/`, except its
  examples, which ctest builds) starts no run, so such a PR has no
  checks to wait for.
  CI minutes are budgeted:
  macOS runners cost about 10x Linux and Windows about 1.7x, and they used
  most of a month's budget in a few days. So macOS (Clang) and Windows
  (MSVC) build only when the workflow is started by hand (`gh workflow run
  CI --ref <branch>`), which the user decides; don't start it unasked.
  macOS is covered by building locally (the main workstation is a Mac);
  Windows users are expected to build under WSL2. Gaps in either are
  accepted for now and fixed when found.
- To wait for CI, run `gh pr checks <n> --watch` in the background, then
  `gh pr checks <n>` for the result. (Start the watch a little after
  pushing: until GitHub registers the checks, it reports none and exits.)
- Keep MSVC in mind anyway: code that warns there (such as unary minus on
  an unsigned value, C4146) fails the Windows build when it is run. For a
  PR whose changes are likely to differ on Windows or macOS (file paths,
  the C library, the build), suggest a manual run to the user.
- ca69 follows ca65 (and ld69 follows ld65) unless `docs/PLAN.md` says
  otherwise. Check behavior against ca65 2.19 before implementing a
  feature (see "Reference material"). Where ca65 and the plan disagree,
  or ca65 does something the plan doesn't cover and a reasonable person
  could choose either way, ask the user; record the answer and the ca65
  behavior in `docs/PLAN.md`. So far the user has chosen to follow ca65
  except for `.org` (per segment, not ca65's global default).
- A CI job cancelled after ~15 minutes with no steps run (seen on macOS)
  means no runner picked it up, not a test failure: rerun it with
  `gh run rerun <run-id> --failed`.
- Jobs that fail within seconds with no steps run, and `gh run view
  <run-id>` saying "The job was not started because recent account
  payments have failed or your spending limit needs to be increased",
  mean the month's CI budget is spent. Then run CI's Linux jobs locally,
  in Docker, on the PR's head commit: `tools/linux-ci/check.sh <branch>`
  (it builds the committed tree, not the working tree). Its passing
  stands in for `gh pr checks`; say so in the PR before merging it.
- `main` has no branch protection yet (GitHub doesn't offer it for private
  repositories on a free plan), so the rules above are enforced by process:
  never push to `main` directly, and confirm `gh pr checks <n>` passes
  (or, when the budget is spent, `tools/linux-ci/check.sh`) before merging
  any PR.
- Making the repository public has its own checklist, under "Making
  the repository public" below; until then the manual is built locally
  and the `.vsix` is built locally.

## Build and test

```
cmake -S . -B build -DCA69_WERROR=ON     # add -DCA69_SANITIZE=ON for ASan/UBSan
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The build defaults to Debug, for working on the tools; the user's
manual tells users to build with `-DCMAKE_BUILD_TYPE=Release` and
install with `cmake --install build [--prefix DIR]` (the tools in
`bin`, `LICENSE` and `README.md` in `share/doc/ca69`). CI builds only
Debug, so a change that might warn only when optimizing (GCC's
`-Wmaybe-uninitialized`, say) is worth a Release build too
(`tools/linux-ci/check.sh --release`, below). The
`install` test installs into the build tree and runs the installed
tools (`tests/install_check.cmake`).

Golden encoding data (needs lwasm and Python 3; never needed by the build):

```
tools/golden.py update tests/golden      # fill in / refresh expectations
tools/golden.py check tests/golden       # compare all expectations with lwasm
```

Images for the tests compared with ca65 (needs cc65 and Python 3; never
needed by the build):

```
tools/ca65ref.py update tests/ca65       # write NAME.bin for each NAME.s or NAME/
tools/ca65ref.py check tests/ca65        # compare every NAME.bin with ca65
```

S-records for the tests compared with as9 (needs as9 and Python 3; never
needed by the build):

```
tools/as9ref.py update tests/as9         # write NAME.s19 for each NAME.asm
tools/as9ref.py check tests/as9          # compare every NAME.s19 with as9
```

S-records for the tests compared with a09 (needs a09 1.68 and Python 3;
never needed by the build):

```
tools/a09ref.py update tests/a09         # write NAME.s19 for each NAME.asm
tools/a09ref.py check tests/a09          # compare every NAME.s19 with a09
```

FLEX binaries for the tests compared with ASMB, TSC's FLEX assembler
(needs flexemu installed and Python 3; never needed by the build):

```
tools/asmbref.py update tests/asmb tests/link/flex.asm   # write NAME.cmd for each NAME.asm
tools/asmbref.py check tests/asmb tests/link/flex.asm    # compare every NAME.cmd with ASMB
tools/asmbref.py list FILE.asm                           # print ASMB's listing of a source
```

Milestone 7's acceptance checks on the two BASIC sources (needs as9,
`reference/ExBasROM.asm`, `../mk2/rom/msbasic.s` with its
`msbasic.bin`, mk2emu and Python 3; never needed by the build):

```
tools/tr69check.py [-v] [exbasrom comments msbasic mk2]   # all four by default
```

Milestone 11's acceptance check, the CoCo's 14 ROM images from
`../coco_roms` through the a09 dialect against their SHA-1s (needs
that checkout and Python 3; never needed by the build):

```
tools/cocorom_check.py [-v] [--out DIR] [BUILD...]       # all ten builds by default
```

Milestone 12's acceptance check, the FLEX sources on flexemu's
`disks/source.dsk` (and `src/tools/cputest.txt`) from `../flexemu`
against ASMB, both through `tr69` and `ca69 --dialect asmb`, and
ld69's `CPUTEST.CMD` run in flexemu (needs flexemu installed, that
checkout, a build in `build`, and Python 3; never needed by the build):

```
tools/flexcheck.py [-v] [--keep DIR] [NAME...]          # every source by default
```

Whether anything in the repository was copied from the reference
sources ("Making the repository public", below; needs Python 3 and
whichever of the checkouts in "Reference material" are present, and
`dsktool` for flexemu's `source.dsk`; never needed by the build):

```
tools/provenance.py [-v] [--ref KIND:PATH]... [asm|c|prose...]   # all three by default
```

The VS Code extension (needs Node.js 22 or later; never needed by the
build, though ctest's `vscode_grammar_words` checks its word lists):

```
cd editors/vscode && npm install         # once, and after package.json changes
npm test                                 # build, unit tests, grammar tests
npm run package                          # ca69-VERSION.vsix
```

CI's Linux jobs, run locally in Docker on a commit, for when GitHub's CI
can't run (needs Docker running; builds the image the first time):

```
tools/linux-ci/check.sh [REF]            # default HEAD; --rebuild first to rebuild the image
tools/linux-ci/check.sh --release [REF]  # the release check's optimized builds instead
```

The user's manual and the man pages (needs mdBook, Python 3, Chrome
or Chromium, and pandoc; never needed by the build): HTML in
`build-manual/manual/html/`, the PDF in
`build-manual/manual/ca69-manual.pdf`, after checking the links, and
the man pages in `build-manual/man/` (which `cmake --install` then
installs):

```
cmake -S . -B build-manual -DCA69_MANUAL=ON
cmake --build build-manual --target manual
```

## Releasing

There has been no release yet. Before one:

1. Run the release check: `gh workflow run release-check --ref
   <branch>` (`.github/workflows/release-check.yml`: GCC and Clang,
   Release and RelWithDebInfo, with `-DCA69_WERROR=ON`, built and
   tested), or, when CI's budget is spent, `tools/linux-ci/check.sh
   --release <branch>`. Optimizing builds give warnings that CI's
   Debug builds don't (#88 fixed two that GCC gave only there), so
   this runs only before a release, at the user's word, not on every
   PR.
2. With the user's agreement, run CI's macOS and Windows jobs
   (`gh workflow run CI --ref <branch>`).
3. Set the version in `CMakeLists.txt` (`project(... VERSION ...)`)
   and in `editors/vscode/package.json`, together: ctest's
   `vscode_grammar_words` checks that they match.
4. Build the manual and the man pages (the `manual` target), which
   check the manual's links.
5. Tag the release on `main` once its PR has merged.

## Making the repository public

The repository is private. Reviewed 2026-12-03; before making it
public:

1. **Provenance.** Checked 2026-12-03, nothing to fix. The checks,
   which `tools/provenance.py` runs (add a09 1.68's source with
   `--ref c:PATH`):
   - The sources and text in `tests/`, `docs/manual/` and
     `editors/vscode/test/` were compared, line by line and comment by
     comment, with `reference/ExBasROM.asm`, `coco_roms`' sources,
     flexemu's `cputest.txt` and the sources on `source.dsk`, the Mk2's
     `msbasic.s`, and lwtools' sources. Nothing was copied (one match,
     a run of `nop`s).
   - The C in `src/`, `tests/` and `tools/mk2emu/` was compared with
     as9's, a09's (1.68 and `coco_roms`'), lwtools', cc65's, flexemu's
     and usim's sources: runs of identical tokens, and runs of
     identical structure once names and literals are replaced. No code
     or comment is shared. The only structural matches are tables of
     `{ "name", value }` pairs and a list of `case`s. The only shared strings are
     interfaces kept for compatibility (cl65's options, ca65's
     `.feature` names, cc65's debug-file and map-file text) and
     generic messages.
   - The manual, man pages, `OBJECT.md` and `LIBRARY.md` share no
     ten-word run with cc65's `doc/`.
   - The Mk2 ROM in `tests/link/mk2/` is the user's own;
     `msbasic.bin` there is a 16-byte stand-in.

   Run `tools/provenance.py` again just before switching, and
   look at anything added since then that came from somewhere else.
2. **What becomes visible.** Every commit's author (`ceharris@vt.edu`),
   every issue and PR with its review comments, and `CLAUDE.md` and
   `docs/PLAN.md` (workstation details, CI-budget notes). Decide
   whether to trim the notes first. Fix the repository's description
   ("A assembler toolchain ...").
3. **The formats freeze.** Once public, any change to the object or
   library format (`docs/OBJECT.md`, `docs/LIBRARY.md`) changes its
   version (see "Conventions"), so land planned changes first, while
   they can still be made in place at 1.0.
4. **Open PRs.** Merge or close them first (the extension's icon,
   #102, before the extension is published).
5. **Optionally, first:** the release check, the macOS and Windows
   jobs, and the manual's build (steps 1, 2 and 4 of "Releasing"),
   whether or not a release is tagged then.

Then, once it is public:

- Add a ruleset for `main` with `gh api`: require a pull request (0
  approvals, since the owner can't approve their own PRs), require the
  four CI jobs that run on PRs (Linux and the developer tools; not
  macOS or Windows, and not the VS Code extension's, which runs only
  when the extension changes) to pass, and block force-pushes and
  deletion. Check the jobs' names first; if they change later, update
  the ruleset.
- Add a workflow that builds the user's manual and deploys it to
  GitHub Pages, as emma65's `pages.yml` does, and change `ci.yml`'s
  `paths-ignore` to `paths` with exclusions (`docs/PLAN.md`,
  "Documentation (milestone 10)").
- Publish the VS Code extension on the Visual Studio Marketplace and
  Open VSX under the publisher `ceharris`, with a workflow that
  publishes on a tag; their tokens go in the repository's secrets
  (`docs/PLAN.md`, milestone 13's "Publishing").
- GitHub's hosted runners are free for public repositories, macOS and
  Windows included. Decide with the user whether macOS and Windows then
  run on every PR, and revise the CI-budget rules under "Workflow" to
  match.
- Turn on Dependabot alerts (the extension's npm dependencies) and
  private vulnerability reporting.

## Layout

- `src/common/` — shared library (`ca69common`): allocation helpers (`mem`),
  string buffer (`strbuf`), string interning (`strpool`), source positions and
  file table (`srcpos`), diagnostics (`diag`), file reading (`fileio`),
  the 6809/6309 opcode table (`opcodes`), expression trees and their
  evaluation (`expr`), object files (`objfile`; `objprint`, what `od69`
  prints), libraries (`libfile`).
- `src/ca69/` — the assembler. Everything but `main.c` is in the `ca69asm`
  library so unit tests can link it: `scanner` (tokens, and the options for how text is read), `input` (the
  stack of files and macro expansions being read, and finding included
  files), `tokreader`
  (token stream with lookahead and a filter), `exprparse` (expression parser), `symtab` (symbol
  table and scopes), `asm` (statements, segments, fragments and layout, fixups), `insn`
  (instruction operands and encoding), `directive` (directives), `cond`
  (conditional assembly), `macro` (macro definitions and expansions,
  `.repeat`), `define` (`.define`, replaced as tokens are read),
  `tokfunc` (the token functions `.concat`, `.left`, `.sprintf`, ...,
  run as tokens become current),
  `structs` (`.struct`, `.union`, `.enum` and `.tag`), `objout`
  (the object file for an assembled source), `listing` (the lines read,
  and the listing written from them with `-l`), `dbginfo` (the lines,
  spans and symbol uses recorded for `-g`'s debug information).
  `driver.c` is the command itself, `ca69_main()`, in the library
  `ca69driver`, which `main.c` and `cl69` call.
  `ca69 --dump-tokens file` prints the token stream and
  `ca69 --dump-code file` the segment, address (outside `.org`, the offset
  in the segment) and bytes of each statement
  (`..` for bytes the linker fills in).
- `src/cl69/` — the driver (`cl69 [options] file...`, as cl65):
  assembles each source and links, calling `ca69_main()` and
  `ld69_main()` in its process with the command lines it makes.
- `src/ld69/` — the linker. Everything but `main.c` is in the `ld69lib`
  library so unit tests can link it: `config` (the ld65-style linker
  configuration), `link` (placement, symbols, fixups, and output as raw
  binary, S-records or Intel HEX), `map` (the map file, `-m`, and the
  label file, `-Ln`), `dbgfile` (cc65's debug file, `--dbgfile`).
  `driver.c` is the command itself, `ld69_main()`, in the library
  `ld69driver`, which `main.c` and `cl69` call.
- `src/od69/` — the object file dumper (`od69 file.o...`; a library
  is dumped as its index, then each member).
- `src/ar69/` — the librarian (`ar69 r|d|t|x lib file...`, as ar65),
  on the library model in `src/common/libfile`.
- `src/tr69/` — the translator of legacy sources (`tr69 --dialect as9
  -o out.s --ld-config out.cfg file...`). Everything but `main.c` is in
  the `tr69lib` library, which `ca69` links too, for `--dialect`:
  `tr69` (the translation's text, its line map, names, `ORG` blocks,
  the linker configuration, and the lines of each file), `as9` (the
  as9 dialect: lines, expressions, directives and instruction operands,
  read as as9 reads them), `a09` (the a09 dialect, read as a09
  reads it, one version at a time from `-D`) and `asmb` (TSC's ASMB,
  in 16 bits, with `LIB`'s files read in, and `&A`-`&C` from `-D`;
  `internal.h` is what they share). `tr69 --dump-lines`
  prints each line of a translation after the source line it came
  from. Its user's guide is the manual's chapter on it
  (`docs/manual/src/tr69.md`).
- `tests/support/` — unit-test macros (`test.h`), the golden-file reader,
  `image_compare` (compares two S-record files or FLEX binaries as
  memory, and FLEX binaries' transfer addresses) and
  `dbgfile_check` (checks a debug file's lines against a map).
- `tests/unit/` — one executable per `test_*.c`, registered in
  `tests/CMakeLists.txt` with `ca69_unit_test(name [LIBS ...] [ARGS ...])`.
- `tests/data/` — input files and expected output for command-line tests.
  Tests that compare output use `ca69_output_test` (`tests/CMakeLists.txt`),
  which runs `tests/run_and_compare.cmake` on copies of the sources in the
  build tree. `tests/data/ar69/` has the modules and expected output of
  the tests of `ar69` and of `od69` on libraries (`ar69_output_test`,
  after the fixture `ar69_objects` assembles the modules).
- `tests/data/listing/` — listing tests (`ca69_listing_test`): sources and
  expected listings, `.lst.in` files configured with the version that the
  listing's first line shows. To refresh one after a deliberate change,
  write the listing with `-l` and put `@PROJECT_VERSION@` in its first line.
- `tests/link/` — sources, configs and expected images for link tests
  (`ld69_link_test` in `tests/CMakeLists.txt`). Pass ld69 `--config`,
  not `-C`, in these tests: cmake takes `-C` as its own option even after
  `-P`. ca69's `-D` has the same problem and no long form, so a test
  that needs a symbol defined assembles a small wrapper source that
  defines it and `.include`s the real one (`direct-checks-abs.s`).
  Tests that check ld69's messages assemble in a fixture
  (`FIXTURES_SETUP`) and match stderr with `PASS_REGULAR_EXPRESSION`.
  `tests/link/mk2/` is the SB 6809 Mk2 ROM, ported from lwasm; its
  README says how its expected image was built, and how
  `ld69_link_mk2_lib` (milestone 8's acceptance) links it from a
  library, and `ld69_link_mk2_dbgfile` (milestone 9's acceptance)
  checks its debug file. `tests/link/lib/` has
  the tests of linking libraries (its README), and
  `tests/link/dbgfile/` the debug file's (its README says how it was
  checked against ld65's). cmake also takes `-L`
  as its own option, so a test of ld69's `-L` runs ld69 directly.
- `tests/golden/` — golden instruction-encoding files; format in its README.
  `test_encoding` compares ca69 with the files listed in
  `CA69_ENCODING_FILES` (`tests/CMakeLists.txt`).
- `tests/ca65/` — tests compared with ca65: CPU-independent sources whose
  images ca69 and ld69 must make as ca65 and ld65 do (`ca65_NAME` in
  ctest), and directories of modules with a `link` file naming the
  libraries to make and the link (tests of several modules); rules for
  writing them in its README.
- `tests/as9/` — tests compared with as9: as9 sources whose bytes tr69,
  ca69 and ld69 must reproduce at as9's addresses (`as9_NAME` in ctest);
  rules for writing them in its README; `as9_dialect_NAME` does the
  same through `ca69 --dialect`. `tests/data/tr69/` has the sources and
  expected output of the command-line tests of `tr69` and `ca69
  --dialect`.
- `tools/golden.py` — developer tool that generates/checks golden files.
- `tools/ca65ref.py` — developer tool that writes/checks the images in
  `tests/ca65/` with ca65, ar65 and ld65.
- `tests/a09/` — tests compared with a09, as `tests/as9/` are with as9
  (its README; `a09_NAME` and `a09_dialect_NAME` in ctest), with
  `-D`'s values in `; -D NAME=VALUE` lines.
- `tools/a09ref.py` — developer tool that writes/checks the S-records in
  `tests/a09/` with a09 1.68 (`a09-1_68`).
- `tools/as9ref.py` — developer tool that writes/checks the S-records in
  `tests/as9/` with as9.
- `tests/asmb/` — tests compared with ASMB, TSC's FLEX assembler: its
  sources and the FLEX binaries ASMB makes from them (its README),
  for the `asmb` dialect (`asmb_NAME` in ctest), with `-D`'s values
  in `* -D NAME=TEXT` lines and `LIB`'s files as `NAME.txt`.
- `tools/asmbref.py` — developer tool that writes/checks the FLEX
  binaries in `tests/asmb/` (and `tests/link/flex.cmd`) with ASMB,
  run in flexemu; `list` prints ASMB's listing of a source.
- `tools/flexcheck.py` — developer tool: milestone 12's acceptance
  check. Builds each source on flexemu's `source.dsk` with ASMB (in
  flexemu, through `asmbref.py`), with `tr69` and with `ca69 --dialect
  asmb`, compares the binaries as memory and transfer address, and
  runs ld69's `CPUTEST.CMD` in flexemu; `--keep` keeps ld69's
  binaries.
- `tools/provenance.py` — developer tool: compares the tracked
  sources and text with the reference sources (`asm`: the tests'
  and the manual's sources with the legacy sources; `c`: the C with
  the other assemblers' and emulators'; `prose`: the Markdown with
  cc65's documentation). It leaves out matches known to be innocent
  (a repeated line, a table, a short string; `-v` shows them) and
  exits 1 when anything else matches.
- `tools/mk2emu/` — developer tool: the SB 6809 Mk2 in usim, and
  `check.py`, which runs `ld69`'s Mk2 ROM and a program on it (its
  README says how to build it).
- `tools/tr69check.py` — developer tool: milestone 7's acceptance
  checks. `ExBasROM.asm` against as9's bytes and where its comments
  start (as9's `w` option), `msbasic.s` against `msbasic.bin`, and the
  Mk2 ROM running that translation as its BASIC in mk2emu.
- `tools/cocorom_check.py` — developer tool: milestone 11's
  acceptance check. Builds each of `coco_roms`' ROMs with `tr69` and
  with `ca69 --dialect a09`, links them with a configuration for ROM
  images that it writes from the translation's, and compares each
  image with its SHA-1; `--out` keeps the images (for XRoar).
- `docs/manual/` — the user's manual, an mdBook book: `book.toml`,
  the chapters in `src/` (in the order of `src/SUMMARY.md`, where a
  chapter not yet written is a draft, `[Title]()`), and `theme/`
  (stylesheets for the screen and for print, `highlight-ca69.js` with
  the highlighting of ` ```ca69 ` and ` ```ld69-config ` code blocks,
  and `manual.js`, the footer). The book is written for the tools'
  users: what the tools do, not how they were built. `docs/PLAN.md`,
  "Documentation (milestone 10)", has its plan. `examples/` has the
  complete examples the chapters include (`{{#include}}`), which
  ctest assembles (the `manual_*` tests in `tests/CMakeLists.txt`),
  with the output they show where they show any; `manual_*_options`
  checks that each option in a tool's `--help` is in its chapter on
  options (`tests/manual_options.cmake`; `manual_*_man_options`, in
  its man page), `manual_ca69_keywords` that
  each keyword in ca69's scanner has an entry in the directive
  reference (`tests/manual_keywords.cmake`), and `manual_ca69_listing*`
  that a listing is the one its chapter shows, but for the first line
  (`tests/manual_listing.cmake`). A change to a tool's
  options or output changes the manual with it. Mention ca65 or ld65
  only where it explains something (why a feature is accepted, or
  where ca69 differs), not to say that ca65 does the same: readers
  who know ca65 know that, and others don't care (review of #70).
- `docs/man/` — the six man pages, `NAME.1.md`, made into `NAME.1`
  by pandoc (`--from markdown-smart`, so that `--` stays two hyphens)
  in the `manual` target, with the version and date from CMake. Options
  are in bold, as man pages have them.
- `tools/manual-pdf.py` — developer tool, run by the `manual` target:
  `check-links` checks the links of the built book, and `pdf` prints
  it with headless Chrome to a PDF whose bookmarks follow
  `SUMMARY.md`'s parts and chapters.
- `.github/workflows/release-check.yml` — the release check (see
  "Releasing"), started only by hand.
- `editors/vscode/` — the VS Code extension (milestone 13), in
  TypeScript: the languages `ca69` and `ld69-config`, their grammars
  and language configurations, the problem matchers (all in
  `package.json`), and `src/extension.ts`, which opens a `.cfg` that
  is an ld69 configuration as one (`src/detect.ts`) and gives the
  editor help (hover, completion, outline, go to definition) from
  modules that don't use VS Code's API, so `node --test` tests them:
  `src/source.ts` (a source's scopes, symbols, includes and segments,
  read from its text, and what a name refers to), `src/workspace.ts`
  (included files, found as ca69 finds them), `src/config.ts` (an
  ld69 configuration's sections, entries and attributes, and what
  goes where the cursor is), `src/help.ts` (the hovers' text) and
  `src/tasks.ts` (the `cl69` build tasks' commands). The
  help's data, `out/data.json`, is made by `scripts/build-data.mjs`
  from the manual's directive reference and chapter on configurations,
  the opcode table and `data/mnemonics.json` (a description of each
  mnemonic, which `tests/vscode_words.cmake` checks too). The ca69 grammar
  is made by `scripts/build-grammar.mjs` from
  `syntaxes/ca69.template.json` and the word lists in
  `syntaxes/words.json`, which `tests/vscode_words.cmake` checks
  against the scanner's keywords and the opcode table, with the
  extension's version against the project's. `test/grammar/` has the
  grammar tests (`vscode-tmgrammar-test`: a source line, then lines
  of `^` marking the scopes its tokens must have), `test/` the unit
  tests (`node --test`). Its CI is `.github/workflows/vscode.yml`,
  which runs only when it changes. Its user's guide is the manual's
  chapter "Editing in VS Code" (`docs/manual/src/vscode.md`).
  Its icon is `images/icon.png`, rendered from `images/icon.svg`
  (the source; the Marketplace takes no SVG icons) at 256x256 with
  headless Chrome: an HTML page holding the SVG as a 256-pixel
  `<img>`, shot with `--headless --hide-scrollbars
  --default-background-color=00000000 --window-size=256,256
  --screenshot=icon.png`.
- `tools/linux-ci/` — developer tool: `check.sh` runs CI's Linux jobs
  (GCC, Clang, Clang with ASan/UBSan, the developer tools' check, and
  the VS Code extension's) on
  a commit in a Docker container made from its `Dockerfile` (Ubuntu
  24.04, as on GitHub's runners, with Node.js 22), or with `--release`
  the release check's. Keep it in step with `.github/workflows/ci.yml`,
  `vscode.yml` and `release-check.yml`.

## Conventions

- Strict C11 (`CMAKE_C_EXTENSIONS OFF`); no POSIX-only APIs in `src/` so the
  code stays portable to Windows.
- Include project headers as `"common/xxx.h"`; generated headers (e.g.
  `version.h`) come from `build/generated`.
- Use the `x*` allocation helpers from `common/mem.h`; they never return NULL.
- Report problems through `common/diag.h` with a `SrcPos`, so messages read
  `file:line:col: error: ...`.
- Functions private to a file are `static` (`-Wmissing-prototypes` is on).
- The golden-file format is implemented twice (`tools/golden.py` and
  `tests/support/golden.c`); change both together.
- The object file format is specified in `docs/OBJECT.md` and implemented
  in `src/common/objfile.c`; change both together. Until the format is
  published (the repository is private), change it in place and keep
  version 1.0. After that, adding a section is a minor version and any
  other change to the format is a major version.
- Likewise the library format: `docs/LIBRARY.md` and
  `src/common/libfile.c`, changed together, under the same rules.
- `docs/OBJECT.md` and `docs/LIBRARY.md` are also the manual's
  appendices (`{{#include}}`d whole), so they are written to read
  there too: no links, and mentions of this repository's files as "in
  ca69's source", not as paths relative to `docs/`.

## Reference material

- `reference/` (ignored by git; the user copies it to each workstation) holds
  the datasheets: `MC6809-MPU.pdf`, `HC63x09E-MPU.pdf`, and
  `motorola-6809-hitachi-6309-programming-reference.pdf`. These are the
  authority when ca69 and lwasm disagree on an encoding. If the directory is
  missing, ask the user rather than assuming the documents are unavailable.
- `reference/` also holds sources and manuals for translating legacy
  sources (milestone 7, `tr69`): `ExBasROM.asm` (6809 Extended BASIC
  for as9, which the Mk2's `msbasic.s` was hand-ported from; CRLF
  lines, Windows-1252 characters in comments) and `TSC-Flex9.pdf`
  (TSC's FLEX assembler, milestone 12's `asmb` dialect; also there as
  `flex_assembler.pdf`, the same file).
- as9, the Motorola 6809 freeware assembler (Albert van der Horst's
  Linux port, from `home.hccnet.nl/a.w.m.van.der.horst/m6809.html`;
  the zip is kept in the directory), may be present at `../as9`. It is
  the reference for the `as9` dialect, which `docs/PLAN.md` describes
  as checked. Its manual is the 68HC11 `as11v2.pdf` on that page, which
  documents a later version with features this as9 lacks: the source
  (`eval.c`, `pseudo.c`, `do9.c`) settles what it does. It is 2004-era
  C; build it with `cc -g -std=gnu89
  -Wno-error=implicit-function-declaration -Wno-error=implicit-int
  -Wno-error=int-conversion -Wno-error=incompatible-pointer-types
  -Wno-error=return-type as9.c -o as9` (it warns a lot, harmlessly).
  Run `as9 x.asm -l s19 now` for a listing (`x.lst`) and S-records
  (`x.s19`); its `bin` output puts all bytes end to end whatever their
  addresses, so compare images made from the S-records. Like lwtools,
  it is a developer tool: the build and the regular tests must not
  depend on it.
- lwtools 4.23 (`lwasm`/`lwlink`) may be present at `../lwtools-4.23`. Use it
  only as a reference and to regenerate golden test files; the build and the
  regular test suite must not depend on it.
- `coco_roms` (github.com/tomctomc/coco_roms), the sources of the
  Tandy Color Computer's ROMs written for a09, may be checked out at
  `../coco_roms`: milestone 11's acceptance (`docs/PLAN.md`, "The a09
  dialect (milestone 11)"). It has no license, so nothing of it is
  copied into this repository. The user has allowed running its
  `Makefile` (`make verify` builds and checks every ROM; build its
  `a09` first with `cc -w -o a09 a09.c`, since the rule's `gcc` is
  Homebrew's GCC 14 on the main workstation, which fails there). Its
  `Makefile` has each ROM's SHA-1. The stock a09 (Hermann Seib's) is
  installed on the main workstation as `a09-1_68` and `a09-1_61`,
  with `a09` a link to 1.68; its `-D` defines nothing a source can use, so give
  values with a file of `EQU`s read first. XRoar (`brew install
  xroar`) runs the CoCo's ROMs. Like lwtools, these are developer tools: the build and the
  regular tests must not depend on them.
- flexemu (github.com/aladur/flexemu, GPL-2.0), the FLEX emulator,
  may be checked out at `../flexemu`: milestone 12's sources
  (`src/tools/cputest.txt`, and the sources and `.CMD` binaries on
  `disks/source.dsk`) and its reference assembler (TSC's ASMB, as
  `ASEMB.CMD` on `disks/system.dsk`). On the main workstation it is
  built from that checkout (3.33.0-alpha) and installed in
  `/usr/local` (`flexemu`, `dsktool`; disks and monitor in
  `/usr/local/share/flexemu`, `flexemu.conf` in `/usr/local/etc`).
  Homebrew has no bottles for Intel macOS any more, and `qt@6` needs
  Xcode for QtWebEngine, so it was built against `qtbase` alone, with
  Homebrew's fmt: `cmake -S . -B bld
  -DCMAKE_PREFIX_PATH="/usr/local/opt/ncurses;/usr/local"
  -DFLEXEMU_QT_MAJOR_VERSION=6 -DCMAKE_INSTALL_RPATH=/usr/local/lib
  -DCMAKE_INSTALL_PREFIX=/usr/local
  -DCMAKE_INSTALL_SYSCONFDIR=/usr/local/etc`, then `cmake --build bld
  -j16` and `cmake --install bld`. To run ASMB headless (as
  `tools/asmbref.py` does): put the
  source on a disk image (`dsktool -f work.dsk -S 80dsdd -y`,
  `dsktool -i work.dsk -t -y x.txt`), run `script -q log.txt flexemu
  -t -T scroll -F 0.0 -f neumon54.hex -p /usr/local/share/flexemu -0
  system.dsk -1 work.dsk -C "ASEMB 1.X,1.X.CMD,+LSY:EXIT" </dev/null`
  (terminal mode needs a terminal, which `script` gives it), and take
  the binary out with `dsktool -x work.dsk -d DIR -y`. A host
  directory as the drive (`-1 DIR`) works for `DIR` but not for
  ASMB, which then stops with "ILLEGAL FILE CONTROL BLOCK SPECIFIED".
  Nothing of flexemu is copied into this repository: the disks hold
  TSC's programs. a09's TSC mode (`-OTSC`) is not ASMB
  (`docs/PLAN.md`, "The asmb dialect (milestone 12)"). Like lwtools,
  these are developer tools: the build and the regular tests must not
  depend on them.
- usim (github.com/raybellis/usim, a 6809 emulator library) may be
  checked out at `../usim`. It runs the SB 6809 Mk2 machine in
  `tools/mk2emu/` (`make -C tools/mk2emu`, then
  `tools/mk2emu/check.py`) to show linked output loading and running.
  Like lwtools, it is a developer tool: the build and the regular tests
  must not depend on it.
- cc65 2.19 (`ca65`, `ld65`, `od65`) is installed in `/usr/local/bin` on
  the main workstation; it is the reference for ca65 syntax and behavior.
  Probe it with small files in the session scratchpad: `ca65 -l x.lst x.s`
  shows addresses and bytes (`r` marks relocatable addresses, `rr`
  linker-filled bytes), and `od65 --dump-segments --dump-imports
  --dump-exports x.o` shows address sizes. ca65 assembles 6502 code, so
  use 6502 instructions (`lda`, `nop`), and don't name symbols or macro
  parameters `a`, `x` or `y`: they are 6502 register names, and the probe
  fails with misleading errors. The cc65 source of that build (Git
  16258d812) may be checked out at `../../6502/cc65`; when a probe
  leaves a question open, `src/ca65/` there (`symtab.c`, `symbol.c`,
  `expr.c`, `pseudo.c`) and `doc/ca65.sgml` settle what ca65 does.
- Link-test images in `tests/link/*.bin` are checked byte for byte
  against lwasm (`lwasm --format=raw`), with the same program written at
  fixed addresses: imported or placed symbols become `equ`s at their
  linked addresses. Known differences to allow for: `*` in a data list
  is the statement's address in lwasm but each value's own in ca69; code
  assembled with `.org` for another address is assembled separately at
  that `org` and brought in with `includebin`; with `--obj`, lwasm
  assumes no direct page, so it assembles an unforced constant address
  below $100 as extended where ca69 uses direct (force it with `<` in the
  lwasm source; see `tests/link/mk2/README.md`).
