# AGENTS.md

Guidance for AI coding agents working in the FreeSpace 2 Open (FSO) source tree.

## Project overview

FSO is the open-source continuation of the FreeSpace 2 game engine (C++, ~C++17),
maintained by the Source Code Project (SCP). It builds the game engine, the
FreeSpace 2 executable, and the FRED mission editors. The codebase is large,
legacy-heavy, and cross-platform (Windows, Linux, macOS).

For a map of the engine's subsystems and where concepts live (so you can navigate
without blind grepping), read **`documentation/ARCHITECTURE.md`** first. Per-module
entry-point guides live under **`documentation/modules/`**.

## Core Philosophies

FSO is, at its core, a project dedicated to preserving the FreeSpace 2 game
experience. We support a vast ecosystem of user-made content as well as the original
retail release, and our foremost aim is to maintain backwards compatibility with that content.

When making gameplay changes, existing behaviours should be preserved - changes that
might affect existing gameplay should be gated behind optional table flags, new scripting API
calls or new sexp functions. When a change alters a default, gate the new default behind
`mod_supports_version(...)` (`mod_table/mod_table.h`), so that only mods that target the new
version get it.

As a retro gaming engine, the userbase spans the gamut of available hardware, from low
performing systems to high-end gaming PCs. Features that require certain hardware features
(for example, presence of specific OpenGL/Vulkan extensions) must be optional with graceful 
fallbacks.

## Repository layout

- `code/` — Core engine source. Organized by subsystem (e.g. `ship/`, `weapon/`,
  `ai/`, `graphics/`, `model/`, `mission/`, `network/`, `scripting/`, `parse/`,
  `math/`, `physics/`, `sound/`, `hud/`, `ui/`). Built as a static library.
- `code/globalincs/` — Globally-included headers (`pstypes.h`, etc.). Included
  first everywhere; treat as the foundation.
- `freespace2/` — The game executable (entry point `freespace.cpp`).
- `fred2/` — Windows (MFC) mission editor.
- `qtfred/` — Cross-platform Qt mission editor (`FSO_BUILD_QTFRED`, ON by
  default except on 32-bit Windows).
- `wxfred2/` — Legacy wxWidgets editor.
- `lib/` — Bundled third-party libraries (vendored; avoid editing).
- `parsers/` — Generated/parser code.
- `test/` — GoogleTest unit tests (`test/src`, `test/test_data`).
- `cmake/` — CMake modules, toolchain, finders, external submodules.
- `ci/`, `.github/workflows/` — CI scripts and workflow definitions.

## Setup

Submodules are required. After cloning:

```bash
git submodule update --init --recursive
```

## Build

The project uses CMake. Build types: `Debug`, `Release`, `FastDebug`.
Always build out-of-source (the top-level `CMakeLists.txt` refuses in-source builds).
Build in your own dedicated directory (e.g. `cmake-build-agent/`) rather than
reconfiguring or reusing `cmake-build-debug/`, `cmake-build-release/`,
`cmake-build-relwithdebinfo/` — those are typically IDE-managed build caches
(CLion, etc.) and touching them can conflict with the user's own tooling. Only
build in one of those directories if the user explicitly directs you to.

Typical Linux configure + build (mirrors CI in `ci/linux/configure_cmake.sh`):

```bash
mkdir -p cmake-build-agent && cd cmake-build-agent
cmake -G Ninja -DCMAKE_BUILD_TYPE=Debug -DFSO_BUILD_TESTS=ON \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON ..
ninja -k 20 all
```

Ninja parallelizes automatically, but pass `-j<N>` (e.g. `-j8`) to cap it if
you're running alongside other builds (IDE, other agents, etc.). Build a
single target instead of `all` when iterating, e.g. `ninja unittests`,
`ninja FRED2` (Windows MFC editor), `ninja qtfred` (needs `FSO_BUILD_QTFRED=ON`,
which is the default except on 32-bit Windows).

Useful CMake options (see top-level `CMakeLists.txt` for the full list):

- `FSO_BUILD_TESTS` — build unit tests (default OFF; turn ON to run tests).
- `FSO_BUILD_FRED2` (Win) / `FSO_BUILD_QTFRED` — build the editors.
- `FSO_BUILD_WITH_OPENGL` / `FSO_BUILD_WITH_VULKAN` — renderer backends.
- `FSO_BUILD_WITH_OPENGL_DEBUG` — enables the OpenGL debug/validation context
  (default OFF); useful when debugging renderer issues.
- `FSO_FATAL_WARNINGS` — warnings become errors (used in CI; keep code clean).
- `FSO_BUILD_INCLUDED_LIBS` — build bundled libs instead of system libs
  (default ON for Win/macOS, OFF for Linux).

## Tests

Unit tests use GoogleTest and are only built when `FSO_BUILD_TESTS=ON`.
The produced binary is `unittests` (under `<build-dir>/bin/`).

```bash
./bin/unittests --gtest_shuffle
# Run a subset:
./bin/unittests --gtest_filter='SomeSuite.*'
```

CI reference: `ci/linux/run_tests.sh` (Debug builds on non-macOS run under valgrind).

## Code style

New code should match `.clang-format` (LLVM-based, customized) and `.editorconfig`.
Where a file uses a different style, match the file. When you edit existing code,
match the format that the surrounding function or struct uses most often. Key
conventions:

- **Indentation:** tabs (width 4) for `.h`/`.cpp`/`.sdr`; spaces (2) for YAML.
- **Column limit:** 120.
- **Pointer alignment:** left (`int* p`).
- **Braces:** opening brace on its own line for functions; same line for
  control statements/namespaces/classes.
- **Includes:** sorted and regrouped; `globalincs/*.h` always come first.
  Order includes by hand.

Match these conventions by hand in code you write; don't run `clang-format`
yourself — reformatting whole files introduces unrelated changes to existing
code. If the user asks you to run a reformat pass, use `git-clang-format`
scoped to your changed lines rather than `clang-format -i` on the whole file.

`.clang-tidy` is also configured and run in CI on clang builds for changed code.

## Language and portability

- Use `nullptr`, not `NULL`, on each line that you add or change. Do not change
  legacy `NULL` lines that you do not touch. CI enforces this: the `modernize-*`
  group in `.clang-tidy` includes `modernize-use-nullptr`, and clang-tidy examines
  the changed lines.
- For numeric casts, use the macros in `code/math/floating.h` (for example `i2fl()`,
  `fl2i()`, `sz2i()`) when one applies. Otherwise, use a C++ cast, not a C-style cast.
- In format strings, use `SIZE_T_ARG` for `size_t` and `PTRDIFF_T_ARG` for
  `ptrdiff_t`, concatenated into the literal (`"count: " SIZE_T_ARG "\n"`). Do not
  write `%zu`, `%zd`, `%lu`, or `%d` for these types. This applies to `mprintf`,
  `Warning`, `Assertion`, `error_display`, `dc_printf`, and similar functions.

## Runtime logging

Two logging macros are defined in `code/globalincs/pstypes.h`, both routed
through `code/osapi/outwnd.cpp`:

- **`mprintf(( "...", args ))`** — general/top-level logging. Always tagged
  under the `"General"` category, which is always enabled, so anything passed
  to `mprintf` always ends up in the log. Warnings and errors (`Warning(...)`,
  `Error(...)`) are surfaced through this path automatically — don't
  hand-log them again with `mprintf`. Use it for one-off, coarse-grained
  events (subsystem init/shutdown, mission load, major state transitions).
- **`nprintf(("Category", "...", args))`** — detailed/opt-in logging. The
  first argument is a category id; categories are looked up against
  `debug_filter.cfg` and are **disabled by default** unless listed in
  `FILTERS_ENABLED_BY_DEFAULT` (currently `error`, `warning`, `general`,
  `scripting` in `code/osapi/outwnd.cpp`). Use `nprintf` for anything verbose
  or developer-facing — pick an existing category where one fits, or a new,
  specific one, so it can be filtered on/off without editing code.

Both macros compile to no-ops in release builds unless `SCP_RELEASE_LOGGING`
is defined (see `LoggingEnabled` in `pstypes.h`), but don't rely on that to
excuse expensive logging: the format-string arguments are still evaluated
every call.

- **Never use `mprintf` for anything that can fire per-frame or multiple
  times per frame** (physics/AI/render inner loops, per-object per-tick
  checks) — it's always-on and will spam the log and hurt performance. Use
  `nprintf` under a specific, off-by-default category instead, so it stays
  silent unless a developer explicitly enables it while debugging.
- Even with `nprintf`, be mindful of per-frame call sites: prefer logging
  transitions/edges (state changed, event fired) over logging steady-state
  conditions every tick, and avoid building the message string when the
  category is unlikely to be enabled.

### Error/warning reporting vs. logging

Separate from `mprintf`/`nprintf`, FSO has a family of user/developer-facing
diagnostics. `Error`, `Warning`, `WarningEx`, and `ReleaseWarning` are declared in
`code/osapi/dialogs.h`; `Assert` is a macro in `code/globalincs/pstypes.h`;
`Assertion` and `UNREACHABLE` are macros in `code/globalincs/toolchain/`.

- **`Assert(expr)`** — a programmer invariant that must never fail; a tripped
  Assert means a bug in engine code, not bad user data. Compiled to a no-op
  check in `NDEBUG` (release) builds, so never rely on its side effects.
- **`UNREACHABLE(msg, ...)`** — for an internal invariant that correct code cannot
  break: for example a switch over an enum translation, a value that was already
  validated, or a fixed combo box index. This is the default for internal state
  machines. Debug builds show an `Error`; release builds only get a compiler hint
  (`__builtin_unreachable()`, or `__assume(false)` on MSVC), so never use it for
  user data.
- **`Error(...)`** — the program is in an unrecoverable state because of
  invalid *user* data (bad mission/table/model file), not a programming
  error — use `Assert`/`Assertion` for those instead. Usually fatal and does
  not return.
- **`Warning(...)`** — a recoverable user-data problem; only shown in debug
  builds.
- **`WarningEx(...)`** — same as `Warning`, but only shown when
  `Cmdline_extra_warn` is set.
- **`ReleaseWarning(...)`** — same as `Warning`, but also shown in release
  builds.
- **`error_display(error_level, ...)`** (`code/parse/parselo.*`) — the
  table-parsing-specific helper; picks Warning/ReleaseWarning/Error based on
  `error_level` and automatically tags the message with the current parse
  file/line. Prefer it over raw `Warning`/`Error` inside `.tbl`/`.tbm`
  parsing code.

## CI pipeline requirements

Every PR is built by `.github/workflows/test-pull_request.yaml` across a full
platform/compiler matrix. A change isn't CI-clean until it satisfies all of the
following:

- **Warnings are fatal.** All CI configs build with `-DFSO_FATAL_WARNINGS=ON`,
  so any compiler warning fails the build. Compile locally with that flag
  before pushing.
- **Compiler/platform matrix:** Linux (gcc-9, gcc-13, clang-16) × (Debug,
  Release), plus extra gcc-13 legs with OpenGL/Vulkan toggled off; Windows
  (MSVC, Win32 and x64) × (Debug, FastDebug, Release); macOS (clang, x86_64 and
  arm64) × (Debug, Release). Code must compile clean on GCC, Clang, and MSVC —
  don't rely on one compiler's extensions or warning behavior.
- **Tests must build and pass:** every CI config builds with
  `-DFSO_BUILD_TESTS=ON` and runs `unittests --gtest_shuffle`. Linux Debug
  additionally runs the suite under valgrind (`--leak-check=full
  --error-exitcode=1`, see `ci/linux/run_tests.sh`), so leaks or
  uninitialized-memory reads in new code fail CI even if the test assertions
  pass.
- **clang-tidy** runs on the Linux clang-16 leg (using the container's
  `clang-tidy-16`) and on the macOS clang legs (via a pip-installed
  `clang-tidy==16.0.4`, version-matched for consistent diagnostics), scoped to
  lines changed relative to the PR base branch (`ci/linux/clang_tidy.sh`,
  checks defined in `.clang-tidy`). It does not run on Windows. Don't
  introduce new clang-tidy findings in touched code.
- **clang-format is not enforced by CI** — there's no automated formatting
  job — but reviewers expect new code to match `.clang-format`. Match the
  style by hand; don't blanket-run `clang-format -i`, since it reformats
  whole files and introduces unrelated churn. Only reformat pre-existing code
  if the user asks, and prefer `git-clang-format` scoped to changed lines.
- **Registered source files:** if a new file isn't added to the relevant
  `CMakeLists.txt`/`source_groups.cmake`, it silently isn't compiled or tested
  at all rather than causing an obvious CI error — verify it's picked up by
  building locally.
- Closest local reproduction of the Linux CI leg:
  ```bash
  cmake -G Ninja -DFSO_FATAL_WARNINGS=ON -DFSO_BUILD_TESTS=ON \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON ..
  ninja -k 20 all && ./bin/unittests --gtest_shuffle
  ```

## Conventions for agents

- This is legacy game-engine code: prefer **minimal, surgical changes** that match
  surrounding style over broad refactors.
- Do **not** edit vendored code under `lib/` or generated files unless explicitly
  required.
- Keep changes warning-clean — CI builds with `FSO_FATAL_WARNINGS=ON`.
- When adding source files, register them with the appropriate `CMakeLists.txt`
  / `source_groups.cmake` in the relevant subdirectory.
- Cross-platform matters: code must compile on GCC, Clang, and MSVC. Avoid
  platform-specific APIs outside `osapi/`, `windows_stub/`, and platform guards.
- Add or update unit tests under `test/src` when changing testable logic.
- For agent-driven changes that affect what the game shows or does, add a regression
  check where it applies: run the same mission on master and on the branch, compare
  the visible result side by side, and diff the logs. Describe the check in the PR.
- When you fix a bug in FRED or qtFRED, check whether the other editor has the same
  bug. If it does, fix both editors in the same change.
- When available, prefer mcp usage over manual exploration of the codebase or
  performing build tasks.
- Update a module guide or skill only when your change makes something in it false.
  Do not put unrelated documentation edits into a PR (one PR, one topic).
- Before you write about a mod in a PR, an issue, a commit message, a code comment, or
  a test, find out if the mod is public. If you cannot find out, ask the user. A
  contributor can find an engine bug while they work on a mod that is not public yet.
  Do not name that mod, and do not include its file names, its table entries, its
  assets, or its story. Describe the bug with retail data, a public mod, or a minimal
  test case.

## Useful references

- Build wiki: https://github.com/scp-fs2open/fs2open.github.com/wiki/Building
- Community/forums: https://www.hard-light.net/forums/
- `Changelog.md` for recent notable changes.
