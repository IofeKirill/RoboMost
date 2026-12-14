# RoboMost simavr helper subset

Unmodified upstream simavr v1.7 source, GPL-3.0-or-later; COPYING is included. The AVR device register headers retain their avr-libc BSD licenses.

Only ATmega328/328P and ATmega2560 cores are built. The RoboMost helper reads Intel HEX and communicates over its process pipes. The build excludes ELF parsing, the network debugger and the standalone upstream CLI. MinGW uses a small BSD strsep compatibility function. See `SOURCE.json` for hashes and `ROBOMOST_PATCHES.md` for the local changes.

The Qt app does not link simavr; the separately built helper links this library. Source must accompany distribution of the helper under its GPL terms.
