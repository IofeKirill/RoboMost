# Third-party components

Three.js 0.180.0 — MIT — https://github.com/mrdoob/three.js

The MIT License

Copyright © 2010-2025 three.js authors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.


Cannon-es 0.20.0 — MIT — https://github.com/pmndrs/cannon-es

/*
 * Copyright (c) 2015 cannon.js Authors
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use, copy,
 * modify, merge, publish, distribute, sublicense, and/or sell copies
 * of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
 * LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
 * OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
 * WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */


## Robot1 assets

Robot1 assembly was supplied by the user as Robot1.rbb. The FBX part geometry and colour palette were obtained from ZMROBO's public RoboBuilder viewer, https://robobuilder.zmrobo.com/, under https://oss-edu.zmrobo.com/robobuilder/parts/. The included GLB is a converted instance of this supplied assembly. Part geometry remains attributed to ZMROBO; the MIT licenses above do not apply to those models. This is an experimental development build. Confirm the vendor's redistribution terms before a public release containing these assets. Controller texture maps are omitted; materials retain their solid colours.

## Robot2 assets

Robot2 was provided by the user as Model2.obj and Model2.mtl exported from Studio. The included GLB converts those supplied assets, separates wheel geometry, merges identical vertices, and normalizes the Studio/LDraw unit (0.4 mm) to metres. The conversion recipe is tools/convert-studio.mjs; pass the user-supplied OBJ, MTL and output GLB as arguments. The original 65 MB OBJ is not duplicated in this source patch. Model assets retain their original rights; engine MIT licenses do not relicense the models.

## Six-legged walker assets

The user supplied the Studio assembly `Шагающий(1).io`, including its custom ZMROBO part geometry. `media/walker/robot.glb` converts all 155 assembly parts using the assembly's verified 0.5 mm/LDU scale. The mechanical profile is `simulator/catalog/walker-profiles/supplied-six-leg.json`; `simulator/studio_import.py` applies it to the matching assembly. Model geometry retains its original rights; the engine MIT licenses do not apply to those assets.

## Camera targets and models

QR Code Generator for JavaScript 2.0.4 is distributed under the MIT terms above. Copyright (c) 2009 Kazuhiko Arase. QR Code is a trademark of DENSO WAVE INCORPORATED. https://github.com/kazuhikoarase/qrcode-generator

AprilTag 36h11 patterns retain the standard IDs and were generated with OpenCV's `DICT_APRILTAG_36h11`. OpenCV is unnecessary for running RoboMost.

The camera simulation and eight camera assemblies are adapted from the supplied ZMROBO extension 6.1.6. Assembly geometry and camera mounts originate in Studio or RoboBuilder. The BE-1756 housing is simplified where original geometry was unavailable. The engine and QR generator licenses do not apply to the models. The matching extension source retains the conversion recipe in `simulator3d/tools/build-camera-robots.py`.
