# Lab agent interface

The lab (F3 in the main hall) shows ships, weapons, props and asteroids. With the lab agent interface, a program can control the lab. The primary users are AI agents that examine models, effects and render settings.

The interface has two parts:

- The engine option `-lab_agent <port>`. The engine opens the lab and accepts commands on this TCP port.
- The script `scripts/lab_agent.py`. It starts the engine and sends commands. It is an MCP server (Model Context Protocol) for agents, and a command line tool. It needs Python 3.10 or later and no other packages.

## Use it from an agent

Add the script as an MCP server. This is the command for Claude Code:

```sh
claude mcp add fso-lab \
  --env FSO_LAB_ENGINE=/path/to/fs2_open \
  --env FSO_LAB_GAME=/path/to/freespace2 \
  -- python3 /path/to/fs2open/scripts/lab_agent.py mcp
```

The server has four tools:

| Tool | Function |
|---|---|
| `lab_start` | Starts the engine and opens the lab. |
| `lab_command` | Sends a list of commands. It stops at the first error. |
| `lab_screenshot` | Returns a picture and the path of the PNG file. |
| `lab_stop` | Closes the engine. |

The MCP server closes the engine that it started when the agent session stops.

## Use it from the command line

```sh
export FSO_LAB_ENGINE=/path/to/fs2_open FSO_LAB_GAME=/path/to/freespace2
scripts/lab_agent.py start --mods MVPS-5.0.3 --vulkan
scripts/lab_agent.py call list '{"kind": "ships", "filter": "ulysses"}'
scripts/lab_agent.py call load '{"type": "ship", "name": "GTF Ulysses"}'
scripts/lab_agent.py call camera '{"azimuth": 30, "elevation": 20}'
scripts/lab_agent.py call set '{"settings": {"wireframe": true}}'
scripts/lab_agent.py screenshot --name ulysses
scripts/lab_agent.py stop
```

The script uses these environment variables as default values:

| Variable | Content |
|---|---|
| `FSO_LAB_ENGINE` | The path of the engine file |
| `FSO_LAB_GAME` | The path of the game folder |
| `FSO_LAB_ARGS` | More engine options, for example `-mod MVPS-5.0.3 -vulkan` |
| `FSO_LAB_PORT` | The TCP port, default 7809 |

An argument of `start` or `lab_start` replaces the same option in `FSO_LAB_ARGS`. The lab uses OpenGL if you do not select Vulkan.

The engine needs an existing pilot. It uses the last pilot if you do not give a name. The start stops with an error if the pilot is from a different game version or language.

## Commands

The command `help` describes all commands and their arguments. The command `list` with the kind `settings` describes all settings: the type, the limits and the current value.

| Command | Function |
|---|---|
| `help`, `state`, `list`, `info` | Read data |
| `load` | Show an object |
| `background` | Load the background of a mission |
| `camera`, `orientation` | Move the camera, turn the object |
| `set`, `reset` | Change settings, go back to the start values |
| `fire`, `set_weapon` | Use the weapon banks and turrets of a ship |
| `animation`, `destroy` | Start an animation, destroy an object or a subsystem |
| `dock_test`, `bay_test` | Test dock points and fighter bays with a second ship |
| `wait`, `screenshot`, `quit` | Wait, make a picture, close the engine |

Remember these facts:

- Without a background, the lab does not light the object. Load a background before you examine materials.
- `load` resets the orientation, the camera distance and the camera offset. Send `camera` and `orientation` after `load`.
- `screenshot` renders 5 frames first and hides the lab windows. Effects that use old frames, such as FSR, need more frames. Use `settle_frames`.
- `state` gives the names and values of all settings that are available. Some settings need a renderer function or a background.

## Protocol

Each request and each reply is one line of JSON in UTF-8. You can use a different client:

```
{"id": 1, "command": "load", "args": {"type": "ship", "name": "GTF Ulysses"}}
{"id": 1, "ok": true, "result": {"object": {"type": "ship", "name": "GTF Ulysses", ...}, ...}}
{"id": 2, "command": "load", "args": {"type": "ship", "name": "Ulyses"}}
{"id": 2, "ok": false, "error": "The ship 'Ulyses' does not exist. ..."}
```

The engine executes the requests of all clients one at a time, in the sequence of their arrival. A `wait` or `screenshot` command delays the commands after it. A `wait` ends after 240 seconds or less.

The engine accepts connections only from the same computer. It has no password. Each program on this computer can send commands while the lab is open. The engine closes a connection that sends a line that is not a JSON object.

## Add a command or a setting

- Commands: `code/lab/agent/lab_agent_commands.cpp`. Add a function and an entry in `lab_agent_commands()`. A command that needs more than one frame returns a task. See `lab_agent_tasks.h`.
- Object types: `code/lab/agent/lab_agent_objects.cpp`. Add an entry in `lab_agent_object_types()`.
- Settings: `code/lab/agent/lab_agent_settings.cpp`. Add an entry in one of the `add...` functions.

The script does not change, because `help` and `list` read these tables.
