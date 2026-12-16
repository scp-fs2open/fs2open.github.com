# Bootstrap manifests

FSO, FRED2, and QtFRED accept `-bootstrap "<absolute manifest path>"`. Quote the manifest path when building a command line. Launchers that provide an argument array can pass the flag and path as separate arguments.

With an active manifest, its `roots` take precedence over `-mod`, including an empty `roots` array. A malformed or unsupported manifest stops startup with a diagnostic. To use the legacy launch flow, omit `-bootstrap`. FSO only loads a manifest selected by the flag. A file named `bootstrap.json` in the preferences directory has no effect on its own.

Launchers can use bootstrap with a single library as well as multiple libraries. This preserves the selected mod's identity when a dependency or DLC comes first in the asset order. Legacy `-mod` takes its primary mod from the first entry. For a retail launch, use an empty `roots` array and omit `mod_id` or set it to `null` to use the default retail profile.

## Capability and format version

`-get_flags json_v2` includes an integer `bootstrap_version` and can be queried on FSO and both editors without initializing SDL. FSO also reports this integer in `json_v1`. It represents the highest manifest version the executable supports. Version 1 is the current format. FSO accepts manifest versions from 1 through its advertised maximum. A launcher should probe the selected executable and write the highest version supported by both sides.

## Version 1

~~~json
{
  "version": 1,
  "mod_id": "blueplanetcomplete",
  "workfolder": "H:/FS2 Library",
  "roots": [
    {
      "path": "G:/Shared Library/patch-1.0.0",
      "user_path": "patch-1.0.0",
      "metadata": { "id": "patch", "type": "mod", "version": "1.0.0", "title": "Optional patch" }
    },
    {
      "path": "D:/Mods/blueplanetcomplete-1.0.0",
      "user_path": "blueplanetcomplete-1.0.0",
      "metadata": { "id": "blueplanetcomplete", "type": "mod", "version": "1.0.0", "title": "Blue Planet" }
    },
    {
      "path": "mvps",
      "user_path": "mvps"
    }
  ]
}
~~~

| Field | Meaning |
| --- | --- |
| `version` | Required positive integer. |
| `mod_id` | Stable ID of the selected mod. Required for nonempty `roots`. Use ASCII letters, digits, hyphens, underscores, and periods. The IDs `.` and `..` are reserved. A manifest with empty `roots` can omit the ID or set it to `null`. |
| `workfolder` | Absolute directory for base game data. Omit it, use `null`, or use an empty string to use the normal launch directory. On Android the fallback is the working folder supplied by Java. |
| `roots` | Required ordered array. Entries can be on separate drives or libraries. |
| `roots[].path` | Existing directory, either absolute or relative to the effective workfolder. Relative roots are resolved from the workfolder every time the manifest is loaded. |
| `roots[].user_path` | Optional relative directory inside the writable profile. Use the same suffix as the previous `-mod` launch when it fits within the profile. Absolute paths and `.` or `..` components are rejected. |
| `roots[].metadata` | Optional object. `id`, `type`, `version`, and `title` are optional strings. The engine matches `id` to `mod_id` to identify primary roots. |

Manifest contents are JSON encoded as UTF-8. Paths containing spaces are supported. On native Unix platforms, CFILE content directories and `user_path` must use ASCII characters due to the existing CFILE directory restriction. The manifest filename itself can use UTF-8.

## Search and write locations

Asset roots mount in manifest order using the CFILE machinery for loose files and VP archives. All roots with a matching `metadata.id` are primary, including separate developer packages belonging to the same mod. If there is no match, the first root is primary. That classification affects filtered CFILE lookups and default profile writes. In the example, the optional patch still has precedence over Blue Planet for duplicate assets.

CFILE searches the primary profile mirrors first, then the secondary mirrors. Each group retains its manifest order. A root with a `user_path` maps to `<preferences>/<user_path>` in a normal profile. When the first primary root omits `user_path`, its profile suffix is `mod_id`. Other roots without `user_path` get no mirror. Ordinary mod-scoped writes select the first primary mirror. CFILE operations that explicitly request shared or base locations keep using the requested location type. Asset roots are read-only for CFILE's automatic writes, including writes routed through its default multiplayer download path.

Portable and Windows legacy launches use `<launch directory>/data/bootstrap-user/<user_path>` for these mirrors. The engine also uses the dedicated subtree under preferences when a normal profile mirror would point into a mounted asset root. Existing files in a normal legacy profile are available when the launcher sends the same relative suffix. Files saved under a different suffix or directly in portable content may need to be copied to the new location. Base game data still comes from the effective workfolder, while preferences and portable config stay anchored to the launch profile. In portable mode with a separate workfolder, base-scoped CFILE data such as pilots still uses the workfolder.

The per-mod settings INI uses `data/<mod_id>_settings.ini` inside the preferences directory. A bootstrap editor can read it and falls back to the main configuration if it is missing. The game initializes a missing mod settings file on first use. Existing settings are reused when the filename matches. Older files keyed to another folder may need to be copied if the user wants to keep those settings. Lua's `getModRootName()` reports `mod_id` for a bootstrap launch. Custom HUD gauges use that ID as their fallback namespace when the mod has no title. Scripts that used the legacy folder name as a persistence key may see a different key. Custom gauge settings saved previously under a versioned directory name may need to be recreated in the HUD configuration.

## Editor launches

FRED2 and QtFRED load the same manifest as the game. When an editor opens a mission from a listed asset root, Save opens Save As at the source mission's location. Ordinary missions outside those roots keep their normal save behavior. Run FreeSpace forwards the original manifest path and launch directory. Keep the manifest available for the lifetime of the editor.

Debug startup logs identify the manifest, version, mod ID, effective workfolder, and ordered roots, and mark each primary root.
