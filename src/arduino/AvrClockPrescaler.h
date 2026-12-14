// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QtGlobal>

extern "C" {
#include "sim_avr.h"
#include "sim_io.h"
#include "avr_eeprom.h"
#include "avr_flash.h"
#include "avr_timer.h"
#include "avr_watchdog.h"
}

namespace studio::arduino {

// Keep simavr's peripheral scheduler in CLK_CPU cycles and the circuit bridge
// in oscillator ticks. Only the cycle-to-tick ratio changes on a CLKPR write.
struct AvrClockPrescaler {
    explicit AvrClockPrescaler(quint64 oscillatorHz) : oscillatorHz(oscillatorHz) {}

    void attach(avr_t *avr, unsigned resetShift = 0) {
        startupShift = resetShift;
        module.kind = "clock-prescaler";
        module.reset = reset;
        avr_register_io(avr, &module);
        avr_register_io_write(avr, Register, write, this);
        reset(&module);
    }

    quint64 ticks(const avr_t *avr) const {
        return ticksAt(avr->cycle);
    }

    quint64 ticksAt(avr_cycle_count_t cycle) const {
        return baseTicks + (qMax(cycle, baseCycle) - baseCycle) * (quint64(1) << shift);
    }

    quint64 cyclesForTicks(quint64 ticks) const {
        const quint64 divider = quint64(1) << shift;
        return (ticks + divider - 1) / divider;
    }

    void advanceIdleTicks(quint64 ticks) {
        baseTicks += ticks;
    }

    void finishInstruction(avr_t *avr) {
        if (nextShift >= 0) {
            // The instruction that writes CLKPR still completes at the old
            // rate. Select a deterministic transition at its boundary.
            changeShift(avr, unsigned(nextShift));
            nextShift = -1;
        }
    }

private:
    static constexpr avr_io_addr_t Register = 0x61;
    static constexpr uint8_t ChangeEnable = 0x80;
    static constexpr uint8_t SelectMask = 0x0f;
    struct Module : avr_io_t {
        AvrClockPrescaler *owner;
    };

    Module module{{}, this};
    const quint64 oscillatorHz;
    quint64 baseTicks = 0;
    avr_cycle_count_t baseCycle = 0;
    unsigned shift = 0;
    unsigned startupShift = 0;
    int nextShift = -1;

    void changeShift(avr_t *avr, unsigned newShift) {
        const auto previousShift = shift;
        baseTicks = ticks(avr);
        baseCycle = avr->cycle;
        shift = newShift;
        avr->frequency = uint32_t(qMax<quint64>(1, oscillatorHz >> shift));
        avr_flash_set_clock(avr, uint32_t(oscillatorHz), uint16_t(1u << newShift));
        if (previousShift != newShift) {
            avr_eeprom_clock_t eepromClock{uint32_t(oscillatorHz), uint16_t(1u << newShift)};
            avr_ioctl(avr, AVR_IOCTL_EEPROM_CLOCK, &eepromClock);
            avr_watchdog_clock_scale_t scale{uint16_t(1u << previousShift), uint16_t(1u << newShift)};
            avr_ioctl(avr, AVR_IOCTL_WATCHDOG_RESCALE_CLOCK, &scale);
            avr_timer_clock_scale_t timerScale{scale.previous_divider, scale.next_divider};
            avr_ioctl(avr, AVR_IOCTL_TIMER_RESCALE_CLOCK('2'), &timerScale);
        }
    }

    static void reset(avr_io_t *io) {
        auto &clock = *static_cast<Module *>(io)->owner;
        clock.changeShift(io->avr, clock.startupShift);
        clock.nextShift = -1;
        avr_core_watch_write(io->avr, Register, uint8_t(clock.startupShift));
    }

    static avr_cycle_count_t expire(avr_t *avr, avr_cycle_count_t, void *) {
        avr_core_watch_write(avr, Register, avr->data[Register] & SelectMask);
        return 0;
    }

    static void write(avr_t *avr, avr_io_addr_t, uint8_t value, void *context) {
        auto &clock = *static_cast<AvrClockPrescaler *>(context);
        const bool unlocked = (avr->data[Register] & ChangeEnable) != 0;
        if (value == ChangeEnable) {
            if (unlocked) return;  // A second unlock must not extend the window.
            avr_core_watch_write(avr, Register, uint8_t(clock.shift | ChangeEnable));
            avr_cycle_timer_register(avr, 4, expire, context);
            return;
        }
        if (!unlocked || (value & ChangeEnable)) return;

        avr_cycle_timer_cancel(avr, expire, context);
        const unsigned select = value & SelectMask;
        if (select <= 8) clock.nextShift = int(select);
        avr_core_watch_write(avr, Register, uint8_t(select <= 8 ? select : clock.shift));
        // Stop decoder batching at this instruction, before any cycles at the
        // new rate are run or timestamped.
        avr->run_cycle_limit = 1;
        avr->run_cycle_count = 0;
    }
};

} // namespace studio::arduino
