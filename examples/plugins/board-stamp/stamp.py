"""An example plugin for ctrlBOARD.

ctrlBOARD starts this program and talks to it over its standard input and output: the program writes one
JSON-RPC request per line and reads one answer per line. The tools are those of ctrlboard-cli mcp; what the
program changes shows on the board at once and can be undone. Anything written to the error output shows
in the Plugins window.
"""
import datetime
import json
import sys

_next_id = 0


def call(method, params=None):
    global _next_id
    _next_id += 1
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": _next_id, "method": method, "params": params or {}}) + "\n")
    sys.stdout.flush()
    answer = json.loads(sys.stdin.readline())
    if "error" in answer:
        raise RuntimeError(answer["error"].get("message", "error"))
    return answer["result"]


def tool(name, **arguments):
    result = call("tools/call", {"name": name, "arguments": arguments})
    text = result["content"][0]["text"]
    if result.get("isError"):
        raise RuntimeError(text)
    try:
        return json.loads(text)
    except ValueError:
        return text


def main():
    call("initialize", {"protocolVersion": "2024-11-05", "capabilities": {}, "clientInfo": {"name": "board-stamp", "version": "1.0"}})
    info = tool("board_info")
    outline = info.get("outline") or [[0.0, 0.0]]
    left = min(point[0] for point in outline) + 1.0
    bottom = max(point[1] for point in outline) - 1.0
    words = "%s  %s" % (info.get("name") or "board", datetime.date.today().isoformat())
    tool("drawing_add", kind="text", layer="F.SilkS", text=words, x1=left, y1=bottom, size=1.0, align="left", valign="bottom")
    print("Written on the front silkscreen: %s" % words, file=sys.stderr)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:  # the window shows what went wrong
        print("Board Stamp: %s" % error, file=sys.stderr)
        sys.exit(1)
