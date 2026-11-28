# Module: def_files — `code/def_files/`

## Purpose
**Built-in default data files, compiled into the executable.** FSO ships a
fallback copy of the tables, shaders, and scripts it cannot start without, so
the engine runs even when a mod (or a bare install) does not supply them.
`cfile` falls back to these when a file is not found on disk or in a VP.

This is why the engine can boot with no `iff_defs.tbl` present. The defaults do
not include content tables such as `ships.tbl` and `weapons.tbl`, so those still
come from the game data or the mod; a total conversion supplies its own.

## Key files
- `def_files.cpp` / `def_files.h` — the lookup API. Both are ordinary
  hand-written sources. `def_files.cpp` pulls in **`embedded_files.inc`**, which
  *is* generated at build time by `target_embed_files()`
  (`cmake/embed_file.cmake`, invoked from `code/CMakeLists.txt`) and defines the
  `Default_files` array.
- `data/tables/` — the default tables: `autopilot.tbl`, `cheats.tbl`,
  `controlconfigdefaults.tbl`, `fonts.tbl`, `game_settings.tbl`,
  `iff_defs.tbl`, `objecttypes.tbl`, `post_processing.tbl`,
  `species_defs.tbl`.
- `ai_profiles.tbl` sits at the **module root**, not under `data/tables/`, on
  purpose. A file at the root gets an empty `path_type`, and
  `cf_search_memory_root()` skips it, so only `defaults_get_file()` can read it.
  `ai_profiles_init()` always parses this default first and then looks for a real
  table with `cf_exists_full()`. If CFile could see the default, the same profiles
  would be parsed twice. For a new default table: put it at the module root when
  the code always parses the default and then a real table on top of it; put it in
  `data/tables/` when CFile only falls back to it.
- `data/effects/` — the built-in shaders (`.sdr`).
- `data/scripts/`, `data/maps/` — default scripts and images.

## Core data structures
- `struct default_file` — one embedded file: its `path_type` (a path string,
  matched against `Pathtypes[]`; empty for built-in-only files), `filename`, a
  pointer to the `data`, and its `size`.
- `defaults_get_file(filename)` — fetch one.
- `defaults_get_all()` — enumerate them.

## Working with it
- To change a default, edit the data file itself — never
  `embedded_files.inc`, which is regenerated on every build.
- A new default file must be registered with the build (see
  `code/source_groups.cmake` and the `target_embed_files()` call in
  `code/CMakeLists.txt`) or it silently will not be embedded.
- Note that the shader sources under `data/effects/` are excluded from
  clang-tidy in `ci/linux/clang_tidy.sh`.

## Configuration tables
It **contains** the default copies of many tables but parses none of them; each
owning module still does the parsing.

## See also
- `code/cfile/` (the fallback lookup), `code/graphics/shaders/` and the
  `data/effects/` shaders, and every module that owns one of the embedded
  tables — `code/iff_defs/`, `code/species_defs/`, `code/mod_table/`,
  `code/ai/`, `code/autopilot/`, `code/controlconfig/`, `code/cheats_table/`.
