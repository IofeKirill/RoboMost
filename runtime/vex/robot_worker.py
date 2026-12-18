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

    def __init__(self, barrier=None):
        self.barrier = barrier

    def write(self, text):
        if text:
            if self.barrier:
                self.barrier()
            send("log", text=text)
        return len(text)

    def flush(self):
        pass


def main():
    job = json.loads(sys.stdin.readline())
    program = job["program"]
    wire = request
    if job.get("timedFrames"):
        import runpy
        helper = Path(__file__).resolve().parents[1] / "zmrobo3d" / "simulator" / "timed_frames.py"
        wire = runpy.run_path(str(helper))["TimedFrames"](request)
    vex._bind(wire, job.get("robot", {}))
    sys.stdout = Console(wire.flush if wire is not request else None)
    scope = {"__name__": "__main__", "__file__": program["filename"], "__builtins__": builtins}
    try:
        try:
            exec(compile(program["source"], program["filename"], "exec"), scope)
        finally:
            if wire is not request:
                wire.flush()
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
