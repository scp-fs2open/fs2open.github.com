# Module: exceptionhandler — `code/exceptionhandler/`

## Purpose
**Legacy Windows crash reporting.** When it is compiled, it catches a
structured exception that escapes `game_main()` and writes a human-readable
crash report — the exception type, the faulting address, register contents, and
a stack walk — so a user can attach it to a bug report.

> **Not built today.** Nothing in the tree defines `GAME_ERRORLOG_TXT`, so no build
> compiles this module. The crash handler that the game installs is
> `crashdump::installCrashHandler()` in `code/globalincs/crashdump.cpp` (called
> from `freespace2/freespace.cpp`).

## Scope and platform
- **Windows only**, and only when `GAME_ERRORLOG_TXT` is defined: the entire
  header is inside that guard. Because no build defines it, the module compiles
  to nothing on all platforms.
- It uses Win32 structured exception handling, so it is one of the few places
  platform-specific code is expected rather than avoided.

## Key files
- `exceptionhandler.cpp` / `exceptionhandler.h` — the whole module.

## API
- `RecordExceptionInfo(PEXCEPTION_POINTERS data, const char* Message)` — the
  single entry point. Where it is compiled, it is the filter of an `__except`
  block around `game_main()` (`freespace.cpp`), not an unhandled-exception
  filter. The header forward-declares `_EXCEPTION_POINTERS` itself specifically
  to avoid pulling `windows.h` into anything that includes it.

## Relationship to the other error paths
This is not the normal way to report a problem. In order of increasing severity:
`Warning()` for a recoverable user-data problem, `Error()` for unrecoverable bad
user data (both in `code/osapi/dialogs.h`), `Assert()` (`globalincs/pstypes.h`)
and `Assertion()` (`globalincs/toolchain/`) for a programmer invariant. A crash
that none of those catch goes to the `crashdump` handler, not to this module.

## Configuration tables
None.

## See also
- `code/globalincs/crashdump.*` (the crash handler that the game installs),
  `code/osapi/dialogs.*` (the normal error reporting),
  `code/osapi/outwnd.*` (the log a crash report accompanies),
  `code/windows_stub/` (the other Windows-specific corner),
  root `AGENTS.md` for the error-reporting conventions.
