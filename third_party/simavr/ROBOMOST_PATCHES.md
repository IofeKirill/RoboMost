# Local RoboMost changes to simavr v1.7

The upstream project, pinned tag and original archive SHA-256 remain recorded
in `SOURCE.json`. These are local changes, not a claim that upstream v1.7
already contains them. Original and patched file hashes are retained there.

## Masked LOW external-interrupt polling

`sim/avr_extint.c` previously scheduled a one-cycle polling timer whenever a
LOW input reached a level-sensitive external interrupt, even with its EIMSK
enable bit clear. The polling callback continued forever while the pin stayed
LOW. Normal circuit feedback supplies LOW values on unused D2/D3, so a simple
Blink program acquired per-cycle timer work despite never enabling INT0/INT1.

The patch:

- Keeps at most one owned polling context per external-interrupt source.
- Starts/repeats polling only while that interrupt is enabled, strict LOW mode
  is selected and its physical input remains LOW.
- Cancels polling when masked, changed to another sense mode, driven HIGH,
  reset or deallocated.
- Watches interrupt-enable and sense-control registers so enabling an
  already-LOW input rearms it without requiring a GPIO transition.
- Queues an enabled held-LOW interrupt even if its flag was set while masked;
  pending status, rather than that old flag alone, prevents duplicate queuing.

`sim/avr_extint.h` adds an opaque owned context pointer to the peripheral state.
All embedded MCU core structures must therefore be rebuilt with that header;
RoboMost links this code statically into its separate helper.

No interrupt is globally disabled to obtain a speedup. Genuine compiled Uno and
Mega tests verify repeated LOW interrupts, masking, re-enabling while still LOW
and switching to a single RISING interrupt. Timing and source evidence are in
`docs/validation/arduino-interaction/v4-timing/` of the application source tree.

The original GPL-3.0-or-later license and copyright notices remain intact.
