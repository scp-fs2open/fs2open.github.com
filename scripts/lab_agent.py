#!/usr/bin/env python3
"""Client for the lab agent interface of the FreeSpace 2 engine.

The engine opens the lab and accepts commands when it starts with "-lab_agent <port>". This file is:

  * an MCP server for agents:        lab_agent.py mcp
  * a tool for the command line:     lab_agent.py start | call | screenshot | stop

It needs only the Python standard library. See scripts/lab_agent.md.
"""

import argparse
import base64
import json
import os
import re
import shlex
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time

DEFAULT_PORT = 7809
START_TIMEOUT = 300.0
# The engine ends a wait after 240 seconds. See MAX_WAIT_SECONDS in lab_agent.cpp.
COMMAND_TIMEOUT = 300.0
STOP_TIMEOUT = 20.0
# An MCP client can refuse a large image. The reply then has only the path.
MAX_IMAGE_BYTES = 3_500_000
MCP_VERSIONS = ("2025-06-18", "2025-03-26", "2024-11-05")


class LabError(Exception):
    """An error that the caller can correct."""


def session_file(port):
    user = os.getuid() if hasattr(os, "getuid") else os.environ.get("USERNAME", "user")
    return os.path.join(tempfile.gettempdir(), f"fso_lab_agent_{user}_{port}.json")


class Lab:
    """The connection to one engine process."""

    def __init__(self, port, engine=None, game=None, engine_args=""):
        self.port = port
        self.engine = engine
        self.game = game
        self.engine_args = engine_args
        self.process = None
        self.connection = None
        self.buffer = b""
        self.next_id = 1

    # Connection

    def connect(self):
        if self.connection is None:
            self.connection = socket.create_connection(("127.0.0.1", self.port), timeout=5)
            self.buffer = b""

    def disconnect(self):
        if self.connection is not None:
            self.connection.close()
            self.connection = None

    def call(self, command, args=None, timeout=COMMAND_TIMEOUT):
        """Sends one command and returns its result."""
        try:
            self.connect()
        except OSError as error:
            raise LabError(f"The lab does not answer on port {self.port}. Start it first. {self.exit_report()}".strip()) from error

        request_id = self.next_id
        self.next_id += 1
        request = {"id": request_id, "command": command, "args": args or {}}
        try:
            self.connection.settimeout(timeout)
            self.connection.sendall(json.dumps(request).encode() + b"\n")
            reply = self.read_reply(request_id, time.monotonic() + timeout)
        except TimeoutError as error:
            self.disconnect()
            raise LabError(f"The command '{command}' gave no reply in {timeout:g} seconds.") from error
        except OSError as error:
            self.disconnect()
            raise LabError(f"The engine closed the connection during the command '{command}'. {self.exit_report(wait=5)}".strip()) from error

        if not reply.get("ok"):
            raise LabError(reply.get("error", "The engine gave an unknown error."))
        return reply.get("result")

    def read_reply(self, request_id, end_time):
        while True:
            while b"\n" not in self.buffer:
                remaining = end_time - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError
                self.connection.settimeout(remaining)
                data = self.connection.recv(65536)
                if not data:
                    raise ConnectionResetError("closed")
                self.buffer += data
            line, self.buffer = self.buffer.split(b"\n", 1)
            reply = json.loads(line)
            if reply.get("id") == request_id:
                return reply

    # Process

    def session(self):
        try:
            with open(session_file(self.port), encoding="utf-8") as file:
                return json.load(file)
        except (OSError, ValueError):
            return {}

    def remove_session(self):
        try:
            os.remove(session_file(self.port))
        except OSError:
            pass

    def exit_report(self, wait=0.0):
        """Describes how the engine stopped. Empty if it runs, or if this process did not start it."""
        if self.process is None:
            return ""
        try:
            code = self.process.wait(timeout=wait)
        except subprocess.TimeoutExpired:
            return ""
        report = f"The engine stopped with the exit code {code}."
        log = self.session().get("log")
        if log:
            report += f" End of its output ({log}):\n{tail(log)}"
        return report

    def start(self, engine=None, game=None, mods=None, pilot=None, vulkan=None, resolution="1920x1080", extra_args=None):
        """Starts the engine and waits until the lab accepts commands."""
        if self.is_running():
            raise LabError(f"A lab already runs on port {self.port}. Use it, or stop it first.")
        # A user can close the lab but not the engine. The port is closed then.
        old_pid = self.engine_pid()
        if old_pid:
            raise LabError(f"The engine from the last start still runs (process {old_pid}), but its lab does not answer. Stop it first.")
        if port_in_use(self.port):
            raise LabError(f"A different program uses the port {self.port}.")

        engine = engine or self.engine
        game = game or self.game
        if not engine or not game:
            raise LabError("Give the engine file and the game folder: --engine and --game, or FSO_LAB_ENGINE and FSO_LAB_GAME.")
        engine = shutil.which(os.path.abspath(os.path.expanduser(engine)))
        game = os.path.expanduser(game)
        if engine is None:
            raise LabError("The engine file does not exist or is not executable.")
        if not os.path.isdir(game):
            raise LabError(f"The game folder '{game}' does not exist.")
        if not re.fullmatch(r"\d+x\d+", resolution):
            raise LabError("The resolution must have the format 1920x1080.")

        # The engine uses the last value of an option, so the arguments of this call come after the configured options
        configured = shlex.split(self.engine_args)
        extra = shlex.split(extra_args or "")
        if mods:
            # The engine joins the values of this option
            configured = without_option(configured, "-mod")
        if vulkan is None:
            vulkan = "-vulkan" in configured + extra
        # Always name the renderer. The engine uses the renderer from the options menu if there is no option.
        renderer = "-vulkan" if vulkan else "-opengl"
        configured, extra = ([arg for arg in args if arg not in ("-vulkan", "-opengl")] for args in (configured, extra))

        command = [engine, *configured, "-lab_agent", str(self.port), "-noninteractive", "-window", "-window_res", resolution,
                   "-render_res", resolution, renderer]
        if mods:
            command += ["-mod", mods]
        if pilot:
            command += ["-pilot", pilot]
        command += extra

        log_handle, log = tempfile.mkstemp(prefix="fso_lab_agent_", suffix=".log")
        # The engine must not write to the standard output of this process, because MCP uses it
        options = {"stdin": subprocess.DEVNULL, "stdout": log_handle, "stderr": subprocess.STDOUT, "cwd": game}
        if os.name == "nt":
            options["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
        else:
            options["start_new_session"] = True
        try:
            self.process = subprocess.Popen(command, **options)
        except OSError as error:
            raise LabError(f"The engine did not start: {error}") from error
        finally:
            os.close(log_handle)

        with open(session_file(self.port), "w", encoding="utf-8") as file:
            json.dump({"pid": self.process.pid, "log": log, "game": game}, file)

        end_time = time.monotonic() + START_TIMEOUT
        while time.monotonic() < end_time:
            report = self.exit_report()
            if report:
                raise LabError(report)
            try:
                self.connect()
                return {"pid": self.process.pid, "log": log, "command": shlex.join(command), "state": self.call("state")}
            except OSError:
                time.sleep(0.25)
        self.process.kill()
        self.process.wait()
        raise LabError(f"The lab did not open in {START_TIMEOUT:g} seconds. End of the engine output ({log}):\n{tail(log)}")

    def is_running(self):
        try:
            self.call("help", timeout=30)
            return True
        except LabError:
            return False

    def engine_pid(self):
        """The process number of the engine from the last start, or None if it does not run."""
        if self.process is not None:
            return self.process.pid if self.process.poll() is None else None
        pid = self.session().get("pid")
        return pid if is_lab_process(pid, self.port) else None

    def stop(self, timeout=30.0):
        """Closes the engine."""
        pid = self.engine_pid()
        try:
            self.call("quit", timeout=timeout)
        except LabError:
            if pid is None:
                self.remove_session()
                raise
            # The lab is closed or does not answer, but the engine runs
            os.kill(pid, signal.SIGTERM)
        self.disconnect()

        result = {"stopped": True}
        if not self.wait_until_stopped():
            pid = self.engine_pid()
            if pid is None:
                raise LabError("The engine did not close.")
            os.kill(pid, getattr(signal, "SIGKILL", signal.SIGTERM))
            self.wait_until_stopped()
            result["forced"] = True
        if self.process is not None:
            result["exit_code"] = self.process.poll()
        self.process = None
        self.remove_session()
        return result

    def wait_until_stopped(self):
        end_time = time.monotonic() + STOP_TIMEOUT
        while time.monotonic() < end_time:
            # The process number is not always known. The port closes when the lab closes.
            if self.engine_pid() is None and not port_in_use(self.port):
                return True
            time.sleep(0.1)
        return False

    def screenshot(self, args):
        result = self.call("screenshot", args)
        # In portable mode, the engine gives a path relative to the game folder
        result["path"] = os.path.normpath(os.path.join(self.session().get("game") or self.game or "", result["path"]))
        return result


def without_option(args, name):
    """Removes an option and its value from a list of arguments."""
    result = []
    skip = False
    for arg in args:
        if skip or arg == name:
            skip = arg == name
        else:
            result.append(arg)
    return result


def is_lab_process(pid, port):
    """Tells if the process is a lab engine for this port. The system can give the number of an old engine to a different program."""
    if not pid or os.name == "nt":
        return False
    try:
        output = subprocess.run(["ps", "-ww", "-p", str(pid), "-o", "args="], capture_output=True, text=True, check=False).stdout
    except OSError:
        return False
    return f"-lab_agent {port} " in output


def port_in_use(port):
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=1):
            return True
    except OSError:
        return False


def tail(path, lines=30):
    try:
        with open(path, encoding="utf-8", errors="replace") as file:
            return "".join(file.readlines()[-lines:]).strip()
    except OSError:
        return ""


# MCP server

SCREENSHOT_PROPERTIES = {
    "name": {"type": "string", "description": "File name without extension. Letters, digits, '-' and '_' only."},
    "settle_frames": {"type": "integer", "minimum": 1, "description": "Frames to render before the screenshot. Default 5."},
    "show_ui": {"type": "boolean", "description": "Keep the lab windows and text in the picture. Default false."},
}

TOOLS = [
    {
        "name": "lab_start",
        "description": "Starts the FreeSpace 2 engine and opens the lab, which shows ships, weapons, props and asteroids. "
        "This opens a window on the computer of the user. Returns the state of the lab.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "engine": {"type": "string", "description": "Path of the engine file. Default: from the server configuration."},
                "game": {"type": "string", "description": "Path of the game folder. Default: from the server configuration."},
                "mods": {"type": "string", "description": "Mod folders with commas between them, highest priority first."},
                "pilot": {"type": "string", "description": "Name of an existing pilot. Default: the last pilot."},
                "vulkan": {"type": "boolean", "description": "True for Vulkan, false for OpenGL. Default: from the server configuration, or OpenGL."},
                "resolution": {"type": "string", "description": "Default 1920x1080."},
                "extra_args": {"type": "string", "description": "More command line options for the engine."},
            },
        },
    },
    {
        "name": "lab_command",
        "description": "Sends commands to the lab. It executes them in sequence and stops at the first error. "
        "Use the command 'help' first: it describes all commands and their arguments. Usual commands: "
        "list {kind, filter}, load {type, name}, background {name}, camera {view, azimuth, elevation, distance}, "
        "set {settings}, info, state, fire, wait. For a picture, use the tool lab_screenshot.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "commands": {
                    "type": "array",
                    "minItems": 1,
                    "items": {
                        "type": "object",
                        "properties": {
                            "command": {"type": "string"},
                            "args": {"type": "object"},
                        },
                        "required": ["command"],
                    },
                }
            },
            "required": ["commands"],
        },
    },
    {
        "name": "lab_screenshot",
        "description": "Makes a picture of the lab. Returns the picture and the path of the PNG file.",
        "inputSchema": {"type": "object", "properties": SCREENSHOT_PROPERTIES},
    },
    {
        "name": "lab_stop",
        "description": "Closes the engine.",
        "inputSchema": {"type": "object", "properties": {}},
    },
]


def text_content(value):
    return {"type": "text", "text": value if isinstance(value, str) else json.dumps(value, ensure_ascii=False)}


def run_commands(lab, commands):
    if not isinstance(commands, list) or not commands:
        raise LabError("'commands' must be a list with one or more commands.")
    results = []
    for number, entry in enumerate(commands):
        try:
            if not isinstance(entry, dict) or not isinstance(entry.get("command"), str):
                raise LabError("Each command must be an object with the string 'command'.")
            results.append(lab.call(entry["command"], entry.get("args")))
        except LabError as error:
            done = f" The {number} commands before it are complete: {json.dumps(results, ensure_ascii=False)}" if results else ""
            raise LabError(f"Command {number + 1} failed: {error}{done}") from error
    return results


def call_tool(lab, name, arguments):
    if name == "lab_start":
        known = TOOLS[0]["inputSchema"]["properties"]
        unknown = sorted(set(arguments) - set(known))
        if unknown:
            raise LabError(f"Unknown arguments: {', '.join(unknown)}.")
        return [text_content(lab.start(**arguments))]
    if name == "lab_command":
        return [text_content(result) for result in run_commands(lab, arguments.get("commands"))]
    if name == "lab_screenshot":
        result = lab.screenshot(arguments)
        content = [text_content(result)]
        with open(result["path"], "rb") as file:
            data = file.read()
        if len(data) <= MAX_IMAGE_BYTES:
            content.append({"type": "image", "data": base64.b64encode(data).decode(), "mimeType": "image/png"})
        else:
            content.append(text_content("The picture is too large for this reply. Read the file."))
        return content
    if name == "lab_stop":
        return [text_content(lab.stop())]
    raise LabError(f"The tool '{name}' does not exist.")


def handle_message(lab, message):
    """Returns the result for one MCP request."""
    method = message.get("method")
    params = message.get("params") or {}

    if method == "initialize":
        requested = params.get("protocolVersion")
        return {
            "protocolVersion": requested if requested in MCP_VERSIONS else MCP_VERSIONS[0],
            "capabilities": {"tools": {}},
            "serverInfo": {"name": "fso-lab", "version": "1.0"},
        }
    if method == "ping":
        return {}
    if method == "tools/list":
        return {"tools": TOOLS}
    if method == "tools/call":
        try:
            return {"content": call_tool(lab, params.get("name"), params.get("arguments") or {})}
        except (LabError, OSError) as error:
            return {"content": [text_content(str(error))], "isError": True}
    raise NotImplementedError(method)


def serve_mcp(lab):
    # The protocol uses UTF-8 on all systems
    sys.stdin.reconfigure(encoding="utf-8")
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")

    # Some clients stop a server with a signal. The engine must close then also.
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))

    try:
        for line in sys.stdin:
            if not line.strip():
                continue
            reply = {"jsonrpc": "2.0", "id": None}
            try:
                message = json.loads(line)
                if not isinstance(message, dict):
                    raise ValueError("not an object")
                if "id" not in message or "method" not in message:
                    continue  # A notification needs no reply
                reply["id"] = message["id"]
                reply["result"] = handle_message(lab, message)
            except ValueError:
                reply["error"] = {"code": -32700, "message": "The message is not correct JSON."}
            except NotImplementedError as error:
                reply["error"] = {"code": -32601, "message": f"The method '{error}' does not exist."}
            except Exception as error:  # Keep the server alive
                reply["error"] = {"code": -32603, "message": f"{type(error).__name__}: {error}"}
            print(json.dumps(reply), flush=True)
    finally:
        # Do not leave an engine window behind that this server started
        if lab.process is not None and lab.process.poll() is None:
            try:
                lab.stop(timeout=5)
            except LabError:
                lab.process.kill()


# Command line

def add_common_options(parser):
    parser.add_argument("--port", type=int, default=int(os.environ.get("FSO_LAB_PORT", DEFAULT_PORT)), help="TCP port of the lab")
    parser.add_argument("--engine", default=os.environ.get("FSO_LAB_ENGINE"), help="path of the engine file (FSO_LAB_ENGINE)")
    parser.add_argument("--game", default=os.environ.get("FSO_LAB_GAME"), help="path of the game folder (FSO_LAB_GAME)")
    parser.add_argument("--engine-args", default=os.environ.get("FSO_LAB_ARGS", ""), metavar="ARGS",
                        help="more engine options as one string, for example --engine-args='-mod MVPS-5.0.3' (FSO_LAB_ARGS)")


def parse_arguments():
    parser = argparse.ArgumentParser(description="Controls the FreeSpace 2 lab.")
    commands = parser.add_subparsers(dest="action", required=True)

    add_common_options(commands.add_parser("mcp", help="run as an MCP server on the standard input and output"))

    start = commands.add_parser("start", help="start the engine and open the lab")
    add_common_options(start)
    start.add_argument("--mods", help="mod folders with commas between them")
    start.add_argument("--pilot", help="name of an existing pilot")
    start.add_argument("--vulkan", action=argparse.BooleanOptionalAction, help="use the Vulkan renderer, or OpenGL with --no-vulkan")
    start.add_argument("--resolution", default="1920x1080")

    call = commands.add_parser("call", help="send one command")
    add_common_options(call)
    call.add_argument("command", help="the command name, for example 'help'")
    call.add_argument("args", nargs="?", default="{}", help="the arguments as a JSON object")

    screenshot = commands.add_parser("screenshot", help="write a PNG file and print its path")
    add_common_options(screenshot)
    screenshot.add_argument("--name")
    screenshot.add_argument("--settle-frames", type=int)
    screenshot.add_argument("--show-ui", action="store_true")

    add_common_options(commands.add_parser("stop", help="close the engine"))
    return parser.parse_args()


def main():
    options = parse_arguments()
    lab = Lab(options.port, options.engine, options.game, options.engine_args)

    if options.action == "mcp":
        serve_mcp(lab)
        return 0

    try:
        if options.action == "start":
            result = lab.start(mods=options.mods, pilot=options.pilot, vulkan=options.vulkan, resolution=options.resolution)
        elif options.action == "call":
            try:
                args = json.loads(options.args)
            except ValueError as error:
                raise LabError(f"The arguments are not correct JSON: {error}") from error
            result = lab.call(options.command, args)
        elif options.action == "screenshot":
            args = {"name": options.name, "settle_frames": options.settle_frames, "show_ui": options.show_ui}
            result = lab.screenshot({key: value for key, value in args.items() if value is not None})
        else:
            result = lab.stop()
    except LabError as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1

    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    sys.exit(main())
