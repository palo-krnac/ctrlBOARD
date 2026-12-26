# Plugins

A plugin is a program of your own that works with the board open in ctrlEDA. It can be written in anything that runs from
the command line (Python, Node.js, PowerShell, a compiled program). It talks to the board through **MCP**, the same tools
that AI agents and `ctrleda-cli mcp` use. What a plugin changes is seen on the board at once and can be undone (Ctrl+Z).

Plugins are managed in **Tools → Plugins → Plugin Manager…**. Installed plugins are in the same menu and start with one
click. What they print (standard error) is shown in the manager window.

## What a plugin is

A folder with the file `plugin.json` and the files of the program:

```json
{
  "id": "board-stamp",
  "name": "Board Stamp",
  "description": "Writes the name of the board and today's date on the silkscreen.",
  "version": "1.0",
  "author": "Name",
  "command": ["python3", "stamp.py"],
  "command_windows": ["python", "stamp.py"]
}
```

- `id` – letters, digits, dots, hyphens and underscores; also the name of the folder once installed.
- `command` – the program and its arguments (an array or one string). A word that is the name of a file of the plugin
  (`stamp.py`, `bin/tool`) becomes its full path; the others (`python3`, `node`) are looked for in PATH.
- `command_windows`, `command_macos`, `command_linux` – the command for that system, if it differs.
- A plugin runs in its own folder, with the environment variables `CTRLEDA_PLUGIN` (id) and `CTRLEDA_PLUGIN_FOLDER`
  (folder).

## How a plugin talks to the board

It writes one JSON-RPC 2.0 request per line to **standard output** and gets one answer per line on **standard input**:
first `initialize`, then `tools/list` (the list of tools with descriptions) and `tools/call`. What the user should see goes
to **standard error**. When the plugin ends, the window shows its exit code.

```python
import json, sys

def call(i, method, params):
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": i, "method": method, "params": params}) + "\n")
    sys.stdout.flush()
    return json.loads(sys.stdin.readline())

call(1, "initialize", {})
info = call(2, "tools/call", {"name": "board_info", "arguments": {}})
print(info["result"]["content"][0]["text"][:200], file=sys.stderr)
```

A whole example is in [examples/plugins/board-stamp](../examples/plugins/board-stamp). A plugin can be tried without the
window too: `ctrleda-cli mcp` has the same on its input and output.

## Installing and safety

- **Install from Folder…** copies the folder of the plugin into the folder of plugins (Open Plugins Folder). A newer
  version replaces the older one.
- A plugin is a program that runs with your rights. ctrlEDA asks before it starts for the first time; "do not ask again for
  this version" holds until `plugin.json` changes.
- The environment variable `CTRLEDA_PLUGINS` names another folder of plugins.
