#!/usr/bin/env python3
"""Bake the E6 button-training robot from its original Studio .io assembly."""

import argparse
import base64
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import struct
import sys
import zipfile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "runtime/zmrobo3d/simulator"))
import studio_import as studio


class Model:
    def __init__(self, data):
        size = struct.unpack_from("<I", data, 12)[0]
        self.doc = json.loads(data[20 : 20 + size])
        content = memoryview(data)[28 + size :]
        self.values = []
        for accessor in self.doc["accessors"]:
            view = self.doc["bufferViews"][accessor["bufferView"]]
            start = view["byteOffset"]
            self.values.append(content[start : start + view["byteLength"]])

    def vertices(self, primitive):
        return list(struct.iter_unpack("<fff", self.values[primitive["attributes"]["POSITION"]]))

    def triangles(self, primitive):
        return list(struct.iter_unpack("<III", self.values[primitive["indices"]]))

    def with_triangles(self, primitive, triangles):
        result = dict(primitive)
        values = [i for triangle in triangles for i in triangle]
        result["indices"] = len(self.doc["accessors"])
        self.doc["accessors"].append({
            "componentType": 5123,
            "count": len(values),
            "type": "SCALAR",
        })
        self.values.append(struct.pack("<" + "H" * len(values), *values))
        return result

    def mesh(self, name, primitives):
        i = len(self.doc["meshes"])
        self.doc["meshes"].append({"name": name, "primitives": primitives})
        return i

    @staticmethod
    def part_bounds(part, coords):
        matrix = part["matrix"]
        return studio.bounds([
            [sum(matrix[axis * 4 + row] * pt[axis] for axis in range(3)) + matrix[12 + row]
             for row in range(3)]
            for pt in coords
        ])

    def moving_node(self, part, name, mesh, coords, displacement):
        nodes = self.doc["nodes"]
        nodes[0]["children"].append(len(nodes))
        nodes.append({"name": name, "translation": [0, 0, 0], "children": [len(nodes) + 1]})
        nodes.append({"name": name + "-mesh", "matrix": part["matrix"], "mesh": mesh})
        bounds = self.part_bounds(part, coords)
        return {
            "node": name,
            "pickBounds": [[round(a, 8), round(b, 8)] for a, b in bounds],
            "travel": [0, -displacement, 0],
        }

    def export(self):
        # Repack only referenced accessors. All vendor CAD meshes here have
        # fewer than 2^16 vertices per primitive, so 16-bit indices fit.
        used = set()
        for mesh in self.doc["meshes"]:
            for primitive in mesh["primitives"]:
                used.update(primitive["attributes"].values())
                used.add(primitive["indices"])
        compact, views, chunks = {}, [], bytearray()
        accessors = self.doc["accessors"]
        for original in sorted(used):
            entry, data = accessors[original], self.values[original]
            if entry["type"] == "SCALAR" and entry["componentType"] == 5125:
                indices = struct.unpack("<" + "I" * entry["count"], data)
                data = struct.pack("<" + "H" * entry["count"], *indices)
                entry["componentType"] = 5123
            chunks.extend(b"\0" * (-len(chunks) % 4))
            entry["bufferView"] = len(views)
            compact[original] = len(views)
            views.append({"buffer": 0, "byteOffset": len(chunks), "byteLength": len(data)})
            chunks.extend(data)
        for mesh in self.doc["meshes"]:
            for primitive in mesh["primitives"]:
                primitive["indices"] = compact[primitive["indices"]]
                primitive["attributes"] = {k: compact[i] for k, i in primitive["attributes"].items()}
        self.doc["accessors"] = [accessors[i] for i in sorted(used)]
        self.doc["bufferViews"] = views
        self.doc["buffers"] = [{"byteLength": len(chunks)}]
        metadata = json.dumps(self.doc, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
        metadata += b" " * (-len(metadata) % 4)
        chunks.extend(b"\0" * (-len(chunks) % 4))
        return (
            struct.pack("<III", 0x46546C67, 2, 28 + len(metadata) + len(chunks))
            + struct.pack("<II", len(metadata), 0x4E4F534A) + metadata
            + struct.pack("<II", len(chunks), 0x004E4942) + chunks
        )


def split_controller_buttons(model):
    part = next(n for n in model.doc["nodes"] if n["name"].startswith("be-5148.dat #"))
    mesh = model.doc["meshes"][part["mesh"]]
    original = next(p for p in mesh["primitives"] if model.doc["materials"][p["material"]]["name"] == "LDraw 71")
    vertices = model.vertices(original)
    remaining = []
    caps = []
    for triangle in model.triangles(original):
        pts = [vertices[index] for index in triangle]
        # The shared carrier below the face stays in place. The three
        # separate exposed keycaps are the grey geometry above this CAD plane
        # in the keyboard end of the housing.
        if min(pt[1] for pt in pts) < -83 and max(pt[2] for pt in pts) < -60:
            caps.append(triangle)
        else:
            remaining.append(triangle)
    adjacent = defaultdict(list)
    for i, triangle in enumerate(caps):
        for vertex in triangle:
            adjacent[vertex].append(i)
    pending = set(range(len(caps)))
    groups = []
    while pending:
        stack = [pending.pop()]
        group = []
        while stack:
            triangle = caps[stack.pop()]
            group.append(triangle)
            for vertex in triangle:
                for neighbor in adjacent[vertex]:
                    if neighbor in pending:
                        pending.remove(neighbor)
                        stack.append(neighbor)
        groups.append(group)
    groups.sort(key=lambda group: min(vertices[i][0] for triangle in group for i in triangle))
    if [len(button) for button in groups] != [166, 506, 166]:
        raise ValueError("The controller keys do not match the reviewed E6 CAD geometry.")
    mesh["primitives"][mesh["primitives"].index(original)] = model.with_triangles(original, remaining)
    result = {}
    for key, triangles in zip(("left", "center", "right"), groups):
        name = "controller-button-" + key
        indices = {index for triangle in triangles for index in triangle}
        split = model.mesh(name, [model.with_triangles(original, triangles)])
        result[key] = model.moving_node(part, name, split, [vertices[i] for i in indices], 0.0015)
    return result


def split_touch_caps(model, devices, boxes):
    meshes = model.doc["meshes"]
    parts = {int(n["name"].split(" #")[1]): n for n in model.doc["nodes"] if n["name"].startswith("be-1621.dat #")}
    if set(parts) != {51, 52} or {d["id"] for d in devices.values()} != set(parts):
        raise ValueError("The two touch sensors do not match the reviewed assembly.")
    for mesh_index in sorted({p["mesh"] for p in parts.values()}):
        mesh = meshes[mesh_index]
        cap = next(p for p in mesh["primitives"] if model.doc["materials"][p["material"]]["name"] == "LDraw 4")
        mesh["primitives"].remove(cap)
        cap_mesh = model.mesh("be-1621-touch-cap", [cap])
        points = model.vertices(cap)
        housing = [point for primitive in mesh["primitives"] for point in model.vertices(primitive)]
        for device in devices.values():
            part = parts[device["id"]]
            if part["mesh"] != mesh_index:
                continue
            name = "touch-cap-" + str(device["id"])
            device["title"] = "Датчик касания BE-1621"
            device["actuation"] = model.moving_node(part, name, cap_mesh, points, 0.003)
            # The imported full-part box included the cap. Give the housing its
            # own bounds so a wall can reach the protruding button first.
            bounds = model.part_bounds(part, housing)
            box = next(box for box in boxes if box["partId"] == device["id"])
            box["center"] = [(lo + hi) / 2 for lo, hi in bounds]
            box["half"] = [(hi - lo) / 2 for lo, hi in bounds]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--media", type=Path, default=ROOT / "resources/simulator3d")
    args = parser.parse_args()
    data = args.source.read_bytes()
    studio.COLORS["10"] = "4b9f4a"
    result = studio.convert(data, {"front": "-Z"})
    descriptor = result["descriptor"]
    if descriptor["controller"] != "E6" or len(descriptor["inventory"]) != 53:
        raise ValueError("Expected the 53-part E6 button-training assembly.")
    model = Model(base64.b64decode(result["glb"]))
    descriptor["controllerButtons"] = split_controller_buttons(model)
    split_touch_caps(model, descriptor["devices"], descriptor["boxes"])
    descriptor.update(
        title="E6 · робот с кнопками",
        ports=[1, 3],
        reversed=[False, False],
        warnings=[
            "Порты моторов и датчиков назначены в модели. Подключение на реальном роботе проверь отдельно.",
            "Масса и составные коллайдеры рассчитаны по сборке.",
        ],
        source={"format": "Studio IO", "sha256": hashlib.sha256(data).hexdigest(), "partCount": 53},
    )
    target = args.media / "e6-buttons"
    previews = args.media / "robot-previews"
    target.mkdir(parents=True, exist_ok=True)
    previews.mkdir(parents=True, exist_ok=True)
    (target / "robot.glb").write_bytes(model.export())
    (target / "robot.json").write_text(json.dumps(descriptor, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    with zipfile.ZipFile(args.source) as archive:
        (previews / "e6-buttons.png").write_bytes(archive.read("thumbnail.png"))


if __name__ == "__main__":
    main()
