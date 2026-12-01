# Mecanum assembly supplied by the user

`robot.glb` and `robot.json` were built from the supplied `Меканум.io` with
`simulator/studio_import.py`. This is the actual assembly, rather than a
procedural approximation of its appearance. The four wheel groups are separate
so the simulator can animate them independently.

The assembly uses BP-7124R/BP-7125L mecanum wheels (95 mm), four BE-9523 motors,
four laser sensors and a lamp. The measured footprint is about 211 × 207 mm;
wheelbase is 116.007 mm and track is 156.998 mm. The assigned motor ports in
front-left/front-right/rear-left/rear-right order are M3/M4/M1/M2. The front
points toward the lamp. Sensor ports: S1 left, S2 rear, S4 right, S5 front;
the lamp is S6.

The source model places the wheel centres at slightly different heights
(about 1.61 mm spread). The converted geometry keeps those positions. The
physical rolling-contact model averages the roller action; individual
rollers are not separate rigid bodies.

The part geometry retains its original ownership. The engine's MIT licence
does not relicense the supplied model assets.
