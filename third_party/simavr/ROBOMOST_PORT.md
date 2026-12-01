# RoboMost simavr helper subset

Unmodified upstream simavr v1.7 source, GPL-3.0-or-later; COPYING is included. The AVR device register headers retain their avr-libc BSD licenses.

Only ATmega328/328P and ATmega2560 cores are built. ELF parsing, network debugger and standalone CLI are excluded. RoboMost helper reads Intel HEX and communicates over its process pipes. `port/gdb_disabled.c` returns an unavailable status for GDB; no debugger is exposed. MinGW uses a small BSD strsep compatibility function. Upstream files are unchanged and individually hashed in SOURCE.json.

The Qt app does not link simavr; the separately built helper links this library. Source must accompany distribution of the helper under its GPL terms.
