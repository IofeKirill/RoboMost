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

## AVR single-bit writes and interrupt flags

The ATmega328P and ATmega2560 execute SBI and CBI on one I/O bit. The core
now excludes read-back values of write-one action bits from these instructions.
For PINx this preserves the PORTx latch of neighboring pins. A full register
write to PINx still toggles every selected bit.

Timer, external-interrupt and pin-change flag registers clear the flags
selected by a firmware write. A zero write leaves them pending.

## Device timing and peripherals

The helper runs the selected oscillator rate and keeps circuit time in
oscillator ticks across protected CLKPR writes. CKDIV8 sets the reset divisor.
Watchdog, active EEPROM programming and the modeled asynchronous Timer2
oscillator preserve their deadlines when the CPU divider changes.

GPIO preserves the firmware PORT latch while peripheral functions drive pins.
The physical pin level feeds PIN reads, including digital input disable and
global pull-up control. The helper supplies the analog comparator inputs.
SPI operates on circuit pins in master and slave modes, with timed master
edges, select arbitration, data order and status/interrupt behavior.

The ATmega328P core models SLEEP enable, wake sources and interrupt-entry
cycles. Timer and ADC clock gates, ADC conversion timing, EEPROM programming
modes, busy time and interrupt handling are covered by firmware probes.

## ATmega328P pin protocols, reset, and Flash

USART0 drives and samples RXD, TXD and XCK. It models asynchronous and
synchronous frames, the USART SPI master mode, transmit buffering, receive
status and interrupts. The byte monitor remains connected to the USART.

The ATmega328P TWI controller drives open-drain SDA and SCL. Its master and
slave state machines observe resolved bus levels, including clock stretching,
arbitration, addressing and ACK/NACK. The circuit uses the pin interface for
UNO and Nano and retains the byte interface for the ATmega2560.

The helper accepts power, reset and ADC reference voltages. Reset and wake
delays follow the nominal clock and fuse configuration. The AVR Flash
controller uses the selected boot section, vector table and lock bits,
including the timed SPM buffer, erase and write operations.

The ADC supports register-selected auto triggers and a 10-bit result using
the selected voltage reference. Timer2 models the synchronization delay of
ASSR register writes and can use pulses at TOSC1 in an internal-clock image.

ATmega328P timers run the dual-slope PWM modes, including TOP/BOTTOM buffer
transfers. Timer1 models the shared TEMP register and the four-clock capture
filter. GTCCR controls the shared Timer0/1 prescaler and the Timer2
prescaler. The helper publishes timer compare edges at their scheduled
cycles even when several edges occur during one CPU instruction.
