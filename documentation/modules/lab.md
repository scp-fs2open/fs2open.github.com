# Module: lab — `code/lab/`

## Purpose
The **Lab** (a.k.a. LabV2) is an in-engine viewer/test bench for inspecting game
assets without building a mission. It can display and manipulate a single ship,
weapon, asteroid, or prop using the real engine renderer, with an ImGui-based
control panel for render flags, texture/lighting options, animations, weapon
firing, docking/bay tests, and backgrounds. It is a game state
(`GS_STATE_LAB`), entered from the main hall, not a separate executable.

## Key files
- `labv2.h` / `labv2.cpp` — public entry points (`lab_init`, `lab_do_frame`,
  `lab_close`) and `enum class LabMode { Asteroid, Ship, Weapon, Prop, None }`.
- `labv2_internal.h` — `getLabManager()` accessor + ImGui includes.
- `manager/lab_manager.{h,cpp}` — `LabManager`: owns state, spawns/changes the
  displayed object, runs per-frame logic, docking/bay tests, cleanup.
- `renderer/lab_renderer.{h,cpp}` — `LabRenderer`: draws the model + HUD, owns
  render flags, lighting/tonemapper/AA/bloom and background settings.
- `renderer/lab_cameras.{h,cpp}` — `LabCamera` / `OrbitCamera` view control.
- `dialogs/lab_ui.{h,cpp}` — `LabUi`: the ImGui control panel (object lists,
  options menus, toolbars, subsystem/weapon/dock test UI).
- `dialogs/lab_ui_helpers.{h,cpp}` — table-text lookups and UI helpers.

## Core data structures / globals
- `LabManager` (single instance via `getLabManager()`) — `CurrentMode`,
  `CurrentObject`/`CurrentClass`/`CurrentSubtype`, docker/bay objects, fire-state
  arrays (`FirePrimaries`/`FireSecondaries`/`FireTurrets`), `flagset<ManagerFlags>`.
- `LabRenderer` (owned by the manager as `Renderer`) — `flagset<LabRenderFlag>`,
  current camera, team color, background. It gets the `gfx_options` as a
  parameter; the member is `LabManager::graphicsSettings`.
- `LabUi` (owned by the manager) — builds the ImGui panels each frame.
- Displayed assets are real engine `object`s (`OBJ_SHIP`/`OBJ_WEAPON`/`OBJ_BEAM`/
  `OBJ_ASTEROID`/`OBJ_PROP`); the `isSafeFor*()` guards validate type before use.

## Major constants / enums
- `LabMode` (Asteroid, Ship, Weapon, Prop, None).
- `LabRotationMode` (Both, Yaw, Pitch, Roll); `ManagerFlags` (`ModelRotationEnabled`).
- `LabRenderFlag` — large render-toggle set (wireframe, full detail, thrusters,
  insignia, per-map disables: diffuse/glow/spec/normal/height/AO, lighting,
  particles, post-processing, orthographic projection, time stopped, …).
- `TextureQuality`, `TextureChannel`, `TextureOverride`, `LabTurretAimType`,
  `BayMode` (Arrival/Departure).
- `LAB_MISSION_NONE_STRING` ("None"), `LAB_TEAM_COLOR_NONE` ("<none>").

## Game-state integration (`freespace.cpp`)
- `GS_EVENT_LAB` → `gameseq_push_state(GS_STATE_LAB)`.
- Enter `GS_STATE_LAB` → `lab_init()`, which only sets the clear colour and saves
  the render settings. `GM_LAB`, the AI pause, and the collision override are set
  when `getLabManager()` first creates the `LabManager`.
- Per frame → `lab_do_frame(flFrametime)` → `LabManager::onFrame()`.
- Close from the Lab → `notify_close()`. The next `onFrame()` calls
  `LabManager::close()`, which restores the cmdline collision flag, frees
  models/asteroids/props, clears `GM_LAB`, and posts `GS_EVENT_PREVIOUS_STATE`.
- Leave the state → `lab_close(reset)`, which restores the saved render settings
  and frees the manager unless the next state is the options menu. It does not
  call `LabManager::close()`.

## Configuration tables
None of its own. The Lab *reads* existing content tables to populate its lists:
`ships.tbl`, `weapons.tbl`, `asteroid.tbl`, `props.tbl` (via
`dialogs/lab_ui_helpers.cpp`), plus lighting/graphics from `lighting_profiles.tbl`.

Table option reference: https://wiki.hard-light.net/index.php/Tables

## Architecture diagram (Lab state + frame)

```mermaid
flowchart TD
    mh["Main hall → GS_EVENT_LAB"] --> push["gameseq_push_state(GS_STATE_LAB)"]
    push --> init["lab_init() (clear colour, save render settings)"]
    init --> mgr["LabManager (getLabManager())<br/>first creation sets GM_LAB, pauses AI"]

    loop["lab_do_frame(frametime)"] --> onframe["LabManager::onFrame()"]
    onframe --> ui["LabUi::create_ui()<br/>ImGui panels: object lists, options, tests"]
    ui -->|user picks asset| change["changeDisplayedObject(LabMode, info_index)<br/>spawns real object (OBJ_SHIP/WEAPON/...)"]
    onframe --> input["handle keyboard/mouse → camera + rotation"]
    onframe --> render["LabRenderer::onFrame()"]
    render --> rmodel["renderModel() → engine model/graphics path"]
    render --> rhud["renderHud()"]
    change -.-> render

    tests["docking / undocking / bay tests<br/>(spawnDockerObject, beginBayTest, ...)"] -.-> onframe

    close["notify_close() → next onFrame()"] --> cleanup["LabManager::close(): cleanup objects,<br/>free models/asteroids/props, clear GM_LAB"]
    cleanup --> prev["gameseq_post_event(GS_EVENT_PREVIOUS_STATE)"]
    prev --> leave["leave state → lab_close(reset)<br/>restore render settings; free manager<br/>unless next state is the options menu"]
```

## See also
- `code/ship/`, `code/weapon/`, `code/asteroid/`, `code/prop/` (assets displayed).
- `code/model/` & `code/graphics/` (rendering), `code/camera/` (view),
  `code/lighting/lighting_profiles.*` (lab lighting), `code/libs/` (ImGui via `lib/imgui`).
- `documentation/ARCHITECTURE.md` (game-state machine, frame loop).
