// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AvrClockPrescaler.h"

#include <QJsonObject>
#include <optional>

extern "C" {
#include "avr_flash.h"
}

namespace studio::arduino {

// ATmega328P reset inputs and startup timing. Hold CPU and peripheral cycle
// counters while the circuit clock continues through a reset or startup.
class AvrPowerController {
public:
    static quint64 oscillatorFrequency(quint64 configuredHz, uint8_t lowFuse) {
        switch (lowFuse & 0x0f) {
        case 2: return 8000000;           // Calibrated internal RC.
        case 3: return 128000;            // Low-power internal RC.
        case 4: case 5: return 32768;    // Watch crystal.
        default: return configuredHz;    // External source and board crystal.
        }
    }

    AvrPowerController(avr_t *avr, AvrClockPrescaler &clock, quint64 oscillatorHz,
                       bool initialStartup = false)
        : avr_(avr), clock_(clock), oscillatorHz_(oscillatorHz),
          resetFlags_(avr->data[Status] & StatusMask) {
        resetHook_.kind = "power-reset";
        resetHook_.reset = coreReset;
        avr_register_io(avr_, &resetHook_);
        avr_register_io_write(avr_, Status, writeStatus, this);
        avr_register_io_write(avr_, Control, writeControl, this);
        avr_->sleep_bod_register = brownThreshold() > 0. ? Control : 0;
        avr_->sleep_startup = sleepStartup;
        avr_->data[OscillatorCalibration] = AVR_ATMEGA328P_OSCCAL_DEFAULT;
        if (initialStartup) requestReset(PowerOnFlag);
    }

    AvrPowerController(const AvrPowerController &) = delete;
    AvrPowerController &operator=(const AvrPowerController &) = delete;

    // Called with already validated input voltages. Capturing inputs from a
    // timer/IRQ callback must never call avr_reset while the core is on stack.
    void applyInputs(const QJsonObject &inputs) {
        if (inputs.contains("GND")) ground_ = inputs.value("GND").toDouble();
        if (inputs.contains("VCC")) supply_ = inputs.value("VCC").toDouble();
        else if (inputs.contains("5V")) supply_ = inputs.value("5V").toDouble();
        if (inputs.contains("RESET")) resetPin_ = inputs.value("RESET").toDouble();
        if (inputs.contains("AVCC")) analogSupply_ = inputs.value("AVCC").toDouble();
        if (inputs.contains("AREF")) analogReference_ = inputs.value("AREF").toDouble();
        avr_->vcc = uint32_t(qRound(supplyVoltage() * 1000));
        avr_->avcc = analogSupply_ ? millivolts(*analogSupply_ - ground_) : avr_->vcc;
        avr_->aref = analogReference_ ? millivolts(*analogReference_ - ground_) : avr_->avcc;
    }

    double supplyVoltage() const { return qBound(0., supply_ - ground_, 5.5); }
    double groundVoltage() const { return ground_; }
    bool halted() const { return halted_; }

    // Evaluate asynchronous reset sources only at safe instruction/step
    // boundaries. Returns true when reset state changes for GPIO publication.
    bool poll() {
        const auto now = clock_.ticks(avr_);
        bool changed = false;
        if (coreResetSeen_) {
            coreResetSeen_ = false;
            resetFlags_ = avr_->data[Status] & StatusMask;
            halted_ = true;
            releaseAt_.reset();
            changed = true;
        }

        oscillatorStopped_ = avr_->state == cpu_Sleeping && !avr_->wake_cycle &&
            (avr_->sleep_mode == 2 || avr_->sleep_mode == 3);
        const auto voltage = supplyVoltage();
        if (!powerHeld_ && (voltage <= 1. || (!powerSampled_ && voltage < 1.5))) {
            powerHeld_ = true;
            brownHeld_ = externalHeld_ = false;
            brownAt_.reset();
            externalAt_.reset();
            requestReset(PowerOnFlag);
            changed = true;
        } else if (powerHeld_ && voltage >= 1.5) {
            powerHeld_ = false;
        }
        powerSampled_ = true;

        if (!powerHeld_) {
            const auto nominal = brownThreshold();
            const bool brownEnabled = !avr_->sleep_bod_disabled || avr_->wake_cycle;
            const bool brownLow = brownEnabled && nominal > 0. && voltage < nominal - .025;
            if (brownHeld_ && voltage >= nominal + .025) brownHeld_ = false;
            if (qualified(brownAt_, !brownHeld_ && brownLow, now, ticksForUsec(2))) {
                brownHeld_ = true;
                requestReset(BrownOutFlag);
                changed = true;
            }
            const bool resetEnabled = avr_->fuse[AVR_FUSE_HIGH] & 0x80; // RSTDISBL active low.
            const bool resetLow = resetEnabled && resetPin_ && *resetPin_ - ground_ <= .5 * voltage;
            if (!resetLow) externalHeld_ = false;
            if (qualified(externalAt_, !externalHeld_ && resetLow, now, ticksForHalfUsec(5))) {
                externalHeld_ = true;
                requestReset(ExternalFlag);
                changed = true;
            }
        }

        if (powerHeld_ || brownHeld_ || externalHeld_ || brownAt_ || externalAt_)
            return changed;
        if (!halted_ || !clockAvailable()) return changed;
        if (!releaseAt_) releaseAt_ = now + startupTicks();
        if (now < *releaseAt_) return changed;
        halted_ = false;
        restartOscillator_ = false;
        releaseAt_.reset();
        return true;
    }

    quint64 limitTicks(quint64 requested) const {
        const auto now = clock_.ticks(avr_);
        for (const auto deadline : {brownAt_, externalAt_, releaseAt_})
            if (deadline && *deadline > now) requested = qMin(requested, *deadline - now);
        return requested;
    }

    void advanceHalted(quint64 requested) {
        clock_.advanceIdleTicks(limitTicks(requested));
    }

private:
    static constexpr avr_io_addr_t Status = 0x54; // MCUSR, data-space address.
    static constexpr avr_io_addr_t Control = 0x55;
    static constexpr avr_io_addr_t ClockPrescale = 0x61;
    static constexpr avr_io_addr_t OscillatorCalibration = 0x66;
    static constexpr uint8_t StatusMask = 0x0f;
    static constexpr uint8_t PowerOnFlag = 1u << 0;
    static constexpr uint8_t ExternalFlag = 1u << 1;
    static constexpr uint8_t BrownOutFlag = 1u << 2;
    static constexpr uint8_t BodSleep = 1u << 6, BodSleepEnable = 1u << 5;
    static constexpr uint8_t BodMask = BodSleep | BodSleepEnable;
    static constexpr uint8_t ControlMask = 0x73; // BODS, BODSE, PUD, IVSEL, IVCE.
    struct ResetHook : avr_io_t {
        AvrPowerController *owner;
    };

    avr_t *const avr_;
    AvrClockPrescaler &clock_;
    const quint64 oscillatorHz_;
    ResetHook resetHook_{{}, this};
    uint8_t resetFlags_ = 0, bodBits_ = 0;
    double ground_ = 0., supply_ = 5.;
    std::optional<double> resetPin_, analogSupply_, analogReference_;
    std::optional<quint64> brownAt_, externalAt_, releaseAt_;
    bool halted_ = false, powerHeld_ = false, brownHeld_ = false, externalHeld_ = false;
    bool restartOscillator_ = false, coreResetSeen_ = false, oscillatorStopped_ = false;
    bool powerSampled_ = false;

    static uint32_t millivolts(double voltage) { return uint32_t(qRound(qBound(0., voltage, 5.5) * 1000)); }
    quint64 ticksForUsec(quint64 microseconds) const {
        return (oscillatorHz_ * microseconds + 999999) / 1000000;
    }
    quint64 ticksForHalfUsec(quint64 halfMicroseconds) const {
        return (oscillatorHz_ * halfMicroseconds + 1999999) / 2000000;
    }

    double brownThreshold() const {
        switch (avr_->fuse[AVR_FUSE_EXT] & 7) {
        case 4: return 4.3;
        case 5: return 2.7;
        case 6: return 1.8;
        default: return 0.;             // 111 disables BOD, the other values are reserved.
        }
    }

    bool clockAvailable() const { return (avr_->fuse[AVR_FUSE_LOW] & 0x0f) != 1; }

    static unsigned stabilizationTicks(uint8_t low) {
        const unsigned source = low & 0x0f;
        const unsigned sut = (low >> 4) & 3;
        if (source >= 6) {
            constexpr unsigned stabilization[] = {258, 258, 1024, 1024, 1024, 16384, 16384, 16384};
            return stabilization[((source & 1) << 2) | sut];
        }
        if (source == 4 || source == 5) return source == 4 ? 1024 : 32768;
        return 6;
    }

    static avr_cycle_count_t sleepStartup(avr_t *avr, uint8_t mode) {
        if (mode != 2 && mode != 3) return 0;
        const unsigned divider = 1u << (avr->data[ClockPrescale] & 0x0f);
        return (stabilizationTicks(avr->fuse[AVR_FUSE_LOW]) + divider - 1) / divider;
    }

    quint64 startupTicks() const {
        const auto low = avr_->fuse[AVR_FUSE_LOW];
        const unsigned source = low & 0x0f;
        const unsigned sut = (low >> 4) & 3;
        quint64 delayUsec = 0;
        if (source >= 6) {
            const unsigned shortDelay = source >= 8 ? 4000 : 4100;
            const unsigned delays[] = {shortDelay, 65000, 0, shortDelay, 65000, 0, shortDelay, 65000};
            delayUsec = delays[((source & 1) << 2) | sut];
        } else if (source == 4 || source == 5) {
            delayUsec = sut == 1 ? 4100 : (sut == 2 ? 65000 : 0);
        } else {
            delayUsec = sut == 1 ? (source == 0 ? 4100 : 4000) : (sut == 2 ? 65000 : 0);
            if (!(avr_->fuse[AVR_FUSE_HIGH] & 0x80)) delayUsec = qMax<quint64>(4000, delayUsec);
        }
        // DS80000855C corrects the reset-timeout tables to 19 clock ticks.
        return 19 + ticksForUsec(delayUsec) + (restartOscillator_ ? stabilizationTicks(low) : 0);
    }

    static bool qualified(std::optional<quint64> &deadline, bool low, quint64 now, quint64 duration) {
        if (!low) { deadline.reset(); return false; }
        if (!deadline) deadline = now + duration;
        if (now < *deadline) return false;
        deadline.reset();
        return true;
    }

    void requestReset(uint8_t cause) {
        const bool powerOn = cause == PowerOnFlag;
        resetFlags_ = powerOn ? cause : uint8_t((avr_->data[Status] & StatusMask) | cause);
        avr_reset(avr_);
        coreResetSeen_ = false;
        halted_ = true;
        restartOscillator_ |= powerOn;
        releaseAt_.reset();
    }

    static void coreReset(avr_io_t *io) {
        auto &power = *static_cast<ResetHook *>(io)->owner;
        avr_core_watch_write(io->avr, Status, power.resetFlags_);
        io->avr->data[OscillatorCalibration] = AVR_ATMEGA328P_OSCCAL_DEFAULT;
        power.bodBits_ = 0;
        power.restartOscillator_ |= power.oscillatorStopped_;
        power.coreResetSeen_ = true;
    }

    static void writeStatus(avr_t *avr, avr_io_addr_t, uint8_t value, void *context) {
        auto &power = *static_cast<AvrPowerController *>(context);
        power.resetFlags_ = uint8_t(avr->data[Status] & value & StatusMask);
        avr_core_watch_write(avr, Status, power.resetFlags_);
    }

    static avr_cycle_count_t expireBodBits(avr_t *avr, avr_cycle_count_t, void *context) {
        auto &power = *static_cast<AvrPowerController *>(context);
        power.bodBits_ = 0;
        avr_core_watch_write(avr, Control, avr->data[Control] & ~BodMask);
        return 0;
    }

    static void writeControl(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *context) {
        auto &power = *static_cast<AvrPowerController *>(context);
        const auto bits = value & BodMask;
        if (bits == BodMask || (bits == BodSleep && power.bodBits_ == BodMask)) {
            power.bodBits_ = bits;
            avr_cycle_timer_register(avr, bits == BodMask ? 4 : 3, expireBodBits, context);
        } else {
            power.bodBits_ = 0;
            avr_cycle_timer_cancel(avr, expireBodBits, context);
        }
        // The flash controller handles IVCE/IVSEL before this callback.
        avr_core_watch_write(avr, addr, (avr->data[addr] & (ControlMask & ~BodMask)) | power.bodBits_);
    }
};

} // namespace studio::arduino
