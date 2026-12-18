"""Bounded write-only frames for a single controller in a 3D scene."""
import threading


class TimedFrames:
    def __init__(self, wire):
        self.wire = wire
        self.frames = []
        self.seconds = 0.0
        self.lock = threading.RLock()

    def flush(self):
        with self.lock:
            if not self.frames:
                return
            frames, seconds = self.frames, self.seconds
            # Detach before writing. A failed operation may have already
            # changed the scene, so a cleanup must never replay it.
            self.frames = []
            self.seconds = 0.0
            self.wire('advance', seconds, [], [], frames)

    def __call__(self, op, *args):
        with self.lock:
            if (op == 'advance' and len(args) in (1, 3)
                    and (len(args) == 1 or not args[1])
                    and type(args[0]) in (float, int) and 0 < args[0] <= .004
                    and threading.active_count() == 1):
                seconds = args[0]
                if self.seconds + seconds > .016000001:
                    self.flush()
                self.frames.append((seconds, args[2] if len(args) == 3 else []))
                self.seconds += seconds
                if len(self.frames) >= 16 or self.seconds >= .016 - 1e-10:
                    self.flush()
                return [] if len(args) == 3 else None
            self.flush()
            return self.wire(op, *args)
