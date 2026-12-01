#!/usr/bin/env python3
"""Refresh the ZMROBO virtual camera module in the two RoboMost 3D bundles.

Run npm install in tools/camera-simulator first, or give this command a path
to a node_modules directory containing the pinned esbuild and QR dependencies.
"""
import re
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent
begin = "// ROBOMOST VIRTUAL CAMERA MODULE BEGIN"
end = "// ROBOMOST VIRTUAL CAMERA MODULE END"
bundles = {
    "browser": ("resources/simulator3d/app.js", "  // src/app.js\n  var $ = ",
                'id === "three" ? { PerspectiveCamera, WebGLRenderTarget, CanvasTexture, MeshBasicMaterial, SRGBColorSpace } : { Vec3, RaycastResult }'),
    "node": ("runtime/zmrobo3d/simulator3d/media/physics.cjs", "// src/devices.js\n", "C5"),
}

for target, (relative, anchor, requires) in bundles.items():
    path = root / relative
    result = subprocess.check_output(
        ["node", str(root / "tools/camera-simulator/build.cjs"), target, *sys.argv[1:]], text=True,
    )
    result = re.sub(
        r"(?m)^([ \t]*// ).*?(qrcode-generator/dist/qrcode\.mjs)$",
        r"\1\2", result,
    )
    module = (
        begin + "\nconst roboMostVision = (() => {\n"
        + f"  const require = (id) => {requires};\n"
        + result + "  return CameraFeatures;\n})();\n" + end + "\n"
    )
    source = path.read_text("utf-8")
    if begin in source:
        source, changed = re.subn(re.escape(begin) + r".*?" + re.escape(end) + "\n", lambda _: module, source, flags=re.S)
        if changed != 1:
            raise RuntimeError(f"Cannot replace virtual camera module in {relative}")
    else:
        if source.count(anchor) != 1:
            raise RuntimeError(f"Cannot find virtual camera module anchor in {relative}")
        source = source.replace(anchor, module + "\n" + anchor, 1)
    path.write_text(source, "utf-8")
