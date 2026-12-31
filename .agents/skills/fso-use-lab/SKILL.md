---
name: fso-use-lab
description: >-
  Controls the FSO lab (the F3 model viewer) through the fso-lab MCP server. It
  shows ships, weapons, props and asteroids, changes render settings and makes
  screenshots. Use when a task needs a picture of a model, texture, effect or
  shader. Use also for a visual check after a renderer change, or to compare
  OpenGL and Vulkan. Use also to test turrets, animations, dock points or
  fighter bays.
---

# FSO: Use the Lab

The `fso-lab` MCP server starts the engine, opens the lab and controls it. You do not
need a mission or a human at the keyboard.

## Before you start

- Make sure that the tools `lab_start`, `lab_command`, `lab_screenshot` and `lab_stop`
  are available. Your client can add a prefix to these names.
- If the tools are not available, use the command line of `scripts/lab_agent.py`. It has
  the same functions. `scripts/lab_agent.md` tells you how to use it and how to add the
  MCP server.
- If you changed engine code, build the engine first. The server starts the file in
  `FSO_LAB_ENGINE`. To test a different build, give its path in the `engine` argument.
- `lab_start` opens a window on the computer of the user. Tell the user before you start it.
- Run only one engine at a time.

## Workflow

1. Start the lab. The mod names are folders in the game folder:

   `lab_start {"mods": "MVPS-5.0.3", "vulkan": true}`

   If the last pilot does not work, give the name of an existing pilot in `pilot`.
2. Find the exact names. Do not guess them:

   `lab_command {"commands": [{"command": "list", "args": {"kind": "ships", "filter": "ulysses"}}, {"command": "list", "args": {"kind": "backgrounds", "filter": "sm1"}}]}`
3. Load a background, then the object, then move the camera:

   `lab_command {"commands": [{"command": "background", "args": {"name": "SM1-01"}}, {"command": "load", "args": {"type": "ship", "name": "GTF Ulysses"}}, {"command": "camera", "args": {"azimuth": 30, "elevation": 20}}]}`
4. Make a picture and look at it:

   `lab_screenshot {"name": "ulysses_before"}`
5. Change one thing, then make a picture with a different name.
6. Close the engine with `lab_stop`.

Put related commands into one `lab_command` call. The call stops at the first error, and
the commands before the error stay in effect.

Send `help` for all commands and their arguments. Send `list` with the kind `settings`
for all settings, their limits and their current values.

## Rules for correct pictures

- **Load a background.** Without one, the lab does not light the object. A dark or flat
  object is then not a renderer fault.
- **Set the camera after `load`.** `load` resets the orientation, the camera distance and
  the camera offset.
- **Use fixed views to compare pictures.** `camera {"view": "front"}` fits the object to
  the screen. `azimuth`, `elevation` and `distance` give the same view each time.
- **Wait for effects.** `screenshot` renders 5 frames first. For methods that use old
  frames, such as FSR, use a larger `settle_frames`, for example 60. For weapons and
  animations, send `wait` with `seconds` before the screenshot.
- **Stop the movement.** For a comparison, set `particles`, `subsystem_movement` and
  `model_rotation` to `false`.
- **Use a new name for each picture.** The same name replaces the old file.
- **Look at the picture.** A successful reply shows only that the file exists. It does not
  show that the picture is correct.

## Recipes

These lines show the commands for `lab_command`, with their arguments.

| Task | Commands |
| --- | --- |
| Examine the mesh | `set {"settings": {"wireframe": true}}` |
| Find the texture map that causes a fault | `set {"settings": {"normal_map": false}}`, then a picture. Do the same for `diffuse_map`, `glow_map`, `specular_map`, `reflection_map`, `environment_map`, `height_map`, `misc_map` and `ao_map`. |
| Examine the light | `set` with `light_factor`, `ambient_factor`, `exposure`, `bloom` or `tonemapper`. With HDR output, `tonemapper` is not available. |
| Examine thrusters | `set {"settings": {"thrusters": true, "afterburners": true}}`, then `camera {"view": "back"}` |
| Fire the primary weapons | `fire {"group": "primary"}`, `wait {"seconds": 1}`, a picture, `fire {"group": "primary", "on": false}` |
| Fire a turret | `info`, then `fire {"group": "turret", "subsystem": <index from info>}` |
| Play an animation | `info`, then `animation {"type": <type from info>}` |
| Test a dock point | `dock_test {"mode": "dock", "ship": "GTT Elysium"}`, then `state` until `dock_test_active` is `false`. `docked` is then `true`. |
| Test a fighter bay | `bay_test {"mode": "arrival", "ship": "GTF Ulysses"}`, then `state` until `bay_test_active` is `false` |
| Undo your changes to settings and camera | `reset` |

`reset` gives the settings the values that they have directly after the current object and
background load. It does not change the `volumetric_*` settings. To get their initial
values, load the background again.

### Compare OpenGL and Vulkan, or two builds

1. Start the first configuration, for example with `"vulkan": false`. Load the background and the object, and set the camera.
2. Make a picture, for example `orion_gl`. Then send `lab_stop`.
3. Start the second configuration, for example with `"vulkan": true`. Send the same commands in the same sequence.
4. Make the second picture, for example `orion_vk`, and compare the two files.

`vulkan` and `engine` have an effect only at the start. You cannot change them while the
engine runs.

## Problems

| Problem | Solution |
| --- | --- |
| `The lab does not answer` | Send `lab_start`. If the engine stopped, the reply has its exit code and the end of its output. |
| `A lab already runs on port ...` | Use this lab, or send `lab_stop` if you started it. If you did not start it, ask the user. |
| `The engine from the last start still runs` | The engine runs, but its lab does not answer. Send `lab_stop` if you started it. |
| A name does not exist | Send `list` with a short `filter`. |
| A setting is not available | It needs a different renderer or background. `list` with the kind `settings` tells you which. |
| The engine stops when you load an object | This can be an engine fault. Read the log file that `lab_start` gave, and tell the user. |

## When you complete the task

- Send `lab_stop`.
- Give the user the paths of the pictures that show the result.
- Tell the user the renderer, the mod, the background and the object of each picture.

## More information

- `scripts/lab_agent.md`: installation, command line and protocol.
- `code/lab/agent/`: the engine part. Add new commands and settings here.
