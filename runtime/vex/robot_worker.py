"""Line-delimited RPC client for a RoboMost VEX IQ simulation."""
import builtins
import json
from pathlib import Path
import sys
import traceback

sys.path.insert(0, str(Path(__file__).resolve().parent))
import vex

channel = sys.stdout


def send(kind, **fields):
    channel.write(json.dumps({"kind": kind, **fields}, ensure_ascii=False) + "\n")
    channel.flush()


def request(op, *args):
    send("call", op=op, args=args)
    line = sys.stdin.readline()
    if not line:
        raise EOFError("RoboMost stopped")
    response = json.loads(line)
    if response.get("error"):
        raise RuntimeError(response["error"])
    return response.get("result")


class Console:
    encoding = "utf-8"

    def write(self, text):
        if text:
            send("log", text=text)
        return len(text)

    def flush(self):
        pass


def main():
    job = json.loads(sys.stdin.readline())
    program = job["program"]
    vex._bind(request, job.get("robot", {}))
    sys.stdout = Console()
    scope = {"__name__": "__main__", "__file__": program["filename"], "__builtins__": builtins}
    try:
        exec(compile(program["source"], program["filename"], "exec"), scope)
    except SystemExit as error:
        if error.code:
            send("error", text=str(error))
            send("done", success=False)
            return
    except Exception:
        send("error", text=traceback.format_exc(limit=5))
        send("done", success=False)
        return
    send("done", success=True)


if __name__ == "__main__":
    main()
