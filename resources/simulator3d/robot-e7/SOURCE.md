# E7 assembly from RoboBuilder

The user supplied `Е7(1).rbb` (identical to `Е7.rbb`). `assembly.json` preserves
the decoded assembly: 31 instances, including the actual BE-5166 E7 controller,
two BE-3582 motors, BP-8919/BP-8000 wheels, and BP-8840/BP-9126 support.

The file encoding and the source coordinate transformation were verified
against ZMROBO's public RoboBuilder viewer:
https://robobuilder.zmrobo.com/assets/useRobotWorkModel-DBM2zXb5.js

FBX geometry is supplied by the vendor viewer at
https://oss-edu.zmrobo.com/robobuilder/parts/original/ . Requests use the viewer's
public Referer. The separate cache of part files is not needed to run the finished model and is omitted from this repository. The vendor
owns the part geometry; the project engine's MIT licenses do not apply to it.
Texture images are not embedded; the original meshes retain solid materials
and the assembly's explicit palette colors.

Rebuild with the development dependencies available through NODE_PATH:

```sh
python3 simulator3d/tools/import-rbb.py E7.rbb --out simulator3d/media/robot-e7 --parts simulator3d/media/robot-e7/parts
```

The profile uses compound box colliders for static parts and separate wheel
and support-ball bodies. E7 motor BE-3582 speed/torque and the total mass remain
estimates; they are marked in the profile rather than attributed to a different
motor. The native model contains no external sensors.
