"""Small independent instruction runner for the EV3 BASIC encoder fixtures only.

Run ev3_basic_tests --fixtures <dir>, then pass <dir> to this file.
Optionally pass the compiled EV3_BC_Sync.rbf as the second argument.
This does not simulate inertia, traction, firmware scheduling or a physical brick.
"""
from pathlib import Path
import math
import operator
import struct
import sys


def trace(image, readings, cycles=None):
    raw = Path(image).read_bytes()
    assert raw[:4] == b"LEGO" and int.from_bytes(raw[4:8], "little") == len(raw)
    assert int.from_bytes(raw[10:12], "little") == 1
    ip = int.from_bytes(raw[16:20], "little")
    local = bytearray(int.from_bytes(raw[24:28], "little"))
    ports, drive, samples, reset, stops, waits = {}, {}, [], [], [], []

    def take(size):
        nonlocal ip
        result = raw[ip:ip+size]
        assert len(result) == size
        ip += size
        return result

    def operand(kind="i", dest=False):
        tag = take(1)[0]
        if tag & 64:
            assert not tag & 32
            idx = int.from_bytes(take({1: 1, 2: 2, 3: 4}[tag & 7]), "little") if tag & 128 else tag & 31
            if dest:
                return idx
            return struct.unpack_from("<" + kind, local, idx)[0]
        assert not dest
        if not tag & 128:
            return tag - 64 if tag & 32 else tag
        value = take({1: 1, 2: 2, 3: 4}[tag & 7])
        if kind == "f":
            return struct.unpack("<f", value)[0]
        return int.from_bytes(value, "little", signed=True)

    def store(kind, value):
        struct.pack_into("<" + kind, local, operand(dest=True), value)

    types = "bhif"
    binary = {0x13: operator.add, 0x17: operator.sub, 0x1b: operator.mul,
              0x47: operator.lt, 0x4b: operator.gt, 0x4f: operator.eq}
    for _ in range(50000):
        op = take(1)[0]
        if 0x30 <= op <= 0x3f:
            value = operand(types[(op - 0x30) // 4])
            target = types[op % 4]
            store(target, float(value) if target == "f" else int(value))
        elif op in binary:
            store("b" if op >= 0x44 else "f", binary[op](operand("f"), operand("f")))
        elif op in (0x40, 0x41, 0x43):
            jump = op == 0x40 or (not operand("b") if op == 0x41 else math.isnan(operand("f")))
            rel = operand()
            if jump:
                ip += rel
        elif op == 0x8d:
            assert operand() == 5
            store("f", math.trunc(operand("f")))
        elif op == 0xb2:
            assert operand() == 0
            reset.append(operand())
        elif op == 0xb3:
            assert operand() == 0
            store("i", readings[operand()])
        elif op == 0xa7:
            assert operand() == 0 and operand() in (2, 4) and operand() == 1
        elif op == 0xa5:
            assert operand() == 0
            mask, speed = operand(), operand("b")
            ports[mask] = speed
        elif op == 0xa6:
            assert operand() == 0
            mask = operand()
            drive[mask] = ports[mask]
        elif op == 0xa3:
            assert operand() == 0
            stops.append((operand(), operand()))
        elif op == 0x85:
            waits.append(operand())
            store("i", waits[-1])
        elif op == 0x86:
            assert operand() == waits[-1]
            samples.append((drive[2], drive[4]))
            if cycles and len(samples) >= cycles:
                break
        elif op == 0x0a:
            assert ip == len(raw)
            break
        else:
            raise AssertionError(f"Unexpected opcode {op:#x} at {ip-1}")
    else:
        raise AssertionError("Fixture did not terminate")
    return drive, samples, reset, stops, waits


def check(folder, demo):
    for b, c in ((100, 100), (110, 100), (100, 110), (140, 100), (100, 140)):
        readings = {1: b, 2: c}
        flags = trace(folder/"encoder_flags.rbf", readings)[0]
        assert flags == ({2: 25} if b == c else {4: 15})
        report = trace(folder/"encoder_report.rbf", readings, 2)[1]
        assert report == [(50, 50)] * 2
        _, samples, resets, _, waits = trace(folder/"encoder_sync.rbf", readings, 2)
        assert samples == [(50 - (b-c), 50 + (b-c))] * 2
        assert resets == [2, 4] and waits == [1, 1]
        print(f"B={b}, C={c}   report={report[0]}   fixed={samples[0]}")
        if demo:
            _, samples, resets, stops, waits = trace(demo, readings)
            delta = max(-25, min(25, b-c))
            assert samples == [(50-delta, 50+delta)] * 300
            assert resets == [2, 4] and waits == [10] * 300
            assert (6, 1) in stops
            print(f"  demo={samples[0]}   300 cycles, 10 ms requested, brake BC")


if __name__ == "__main__":
    check(Path(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else None)
