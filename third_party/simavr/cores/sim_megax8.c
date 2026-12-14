/*
	sim_megax8.c

	Copyright 2008, 2009 Michel Pollet <buserror@gmail.com>

 	This file is part of simavr.

	simavr is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	simavr is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with simavr.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <stddef.h>
#include "sim_avr.h"
#include "sim_core.h"

#include "sim_megax8.h"

static int mx8_sleep_can_wake(avr_t * avr, const avr_int_vector_t * vector)
{
	struct mcu_t * mcu = (struct mcu_t *)avr;
	const uint8_t mode = avr->sleep_mode;
	if (mode == 0 || vector == &mcu->watchdog.watchdog ||
		vector == &mcu->portb.pcint || vector == &mcu->portc.pcint ||
		vector == &mcu->portd.pcint)
		return 1;
	for (unsigned i = 0; i < ARRAY_SIZE(mcu->extint.eint); ++i) {
		if (vector == &mcu->extint.eint[i].vector)
			return avr_regbit_get_array(avr, mcu->extint.eint[i].isc, 2) == 0;
	}
	if (vector == &mcu->twi.twi) {
		const uint8_t status = avr->data[mcu->twi.r_twsr] & 0xf8;
		return status == 0x60 || status == 0x68 || status == 0x70 ||
			status == 0x78 || status == 0xa8 || status == 0xb0;
	}
	if (mode == 1 && (vector == &mcu->adc.adc ||
		vector == &mcu->eeprom.ready || vector == &mcu->selfprog.flash))
		return 1;
	const int timer2_active = mode == 3 || mode == 7 ||
		(mode == 1 && avr_regbit_get(avr, mcu->timer2.as2));
	return timer2_active && avr->sreg[S_I] &&
		(vector == &mcu->timer2.overflow ||
		vector == &mcu->timer2.comp[AVR_TIMER_COMPA].interrupt ||
		vector == &mcu->timer2.comp[AVR_TIMER_COMPB].interrupt);
}

static void mx8_sleep_gate(avr_t * avr, int sleeping)
{
	struct mcu_t * mcu = (struct mcu_t *)avr;
	const uint8_t mode = avr->sleep_mode;
	const int timer2_active = mode == 0 || mode == 3 || mode == 7 ||
		(mode == 1 && avr_regbit_get(avr, mcu->timer2.as2));
	avr_timer_clock_gate(&mcu->timer0, AVR_TIMER_GATE_SLEEP, sleeping && mode != 0);
	avr_timer_clock_gate(&mcu->timer1, AVR_TIMER_GATE_SLEEP, sleeping && mode != 0);
	avr_timer_clock_gate(&mcu->timer2, AVR_TIMER_GATE_SLEEP, sleeping && !timer2_active);
	avr_adc_clock_gate(&mcu->adc, (sleeping && mode > 1) || avr_regbit_get(avr, mcu->acomp.pradc));
	avr_usart_clock_gate(&mcu->usart, avr_regbit_get(avr, mcu->usart.uart.disabled),
		sleeping && mode != 0);
	if (sleeping && (mode == 0 || mode == 1) &&
		!avr_regbit_get(avr, mcu->acomp.pradc))
		avr_adc_sleep_start(&mcu->adc);
}

static void mx8_sleep_register_write(avr_t * avr, avr_io_addr_t addr,
		uint8_t value, void * context)
{
	(void)context;
	avr_core_watch_write(avr, addr, value & 0x0f);
}

static void mx8_prr_write(avr_t * avr, avr_io_addr_t addr, uint8_t value, void * context)
{
	struct mcu_t * mcu = context;
	avr_core_watch_write(avr, addr, value & 0xef);
	avr_timer_clock_gate(&mcu->timer0, AVR_TIMER_GATE_PRR, avr_regbit_get(avr, mcu->timer0.disabled));
	avr_timer_clock_gate(&mcu->timer1, AVR_TIMER_GATE_PRR, avr_regbit_get(avr, mcu->timer1.disabled));
	avr_twi_clock_gate(&mcu->twi);
	avr_timer_clock_gate(&mcu->timer2, AVR_TIMER_GATE_PRR,
		avr_regbit_get(avr, mcu->timer2.disabled) && !avr_regbit_get(avr, mcu->timer2.as2));
	avr_adc_clock_gate(&mcu->adc, avr_regbit_get(avr, mcu->acomp.pradc));
	avr_usart_clock_gate(&mcu->usart, avr_regbit_get(avr, mcu->usart.uart.disabled),
		mcu->usart.sleep_gated);
}

static void mx8_gtccr_write(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *context)
{
	struct mcu_t *mcu = context;
	const uint8_t previous = avr->data[addr];
	const uint8_t sync = 1 << mcu->psrsync.bit;
	const uint8_t async = 1 << mcu->timer2.async_prescaler_reset.bit;
	const uint8_t tsm = 1 << mcu->tsm.bit;
	const int hold_sync = (value & (tsm | sync)) == (tsm | sync);
	const int hold_async = (value & (tsm | async)) == (tsm | async);
	const int async_pending = !(previous & tsm) && avr_regbit_get(avr, mcu->timer2.as2) &&
		((value | previous) & async);
	if ((value & sync) && !(previous & tsm && previous & sync)) {
		avr_timer_prescaler_reset(&mcu->timer0);
		avr_timer_prescaler_reset(&mcu->timer1);
	}
	if ((value & async) && !(previous & tsm && previous & async))
		avr_timer_prescaler_reset(&mcu->timer2);
	avr_timer_clock_gate(&mcu->timer0, AVR_TIMER_GATE_SYNC, hold_sync);
	avr_timer_clock_gate(&mcu->timer1, AVR_TIMER_GATE_SYNC, hold_sync);
	avr_timer_clock_gate(&mcu->timer2, AVR_TIMER_GATE_SYNC, hold_async);
	avr_core_watch_write(avr, addr, value & tsm ?
		value & (tsm | sync | async) : async_pending ? async : 0);
}

void mx8_init(struct avr_t * avr)
{
	struct mcu_t * mcu = (struct mcu_t*)avr;

	avr_eeprom_init(avr, &mcu->eeprom);
	avr_flash_init(avr, &mcu->selfprog);
	avr_watchdog_init(avr, &mcu->watchdog);
	avr_extint_init(avr, &mcu->extint);
	avr_ioport_init(avr, &mcu->portb);
	avr_ioport_init(avr, &mcu->portc);
	avr_ioport_init(avr, &mcu->portd);
	avr_usart_init(avr, &mcu->usart);
	avr_acomp_init(avr, &mcu->acomp);
	avr_adc_init(avr, &mcu->adc);
	avr_timer_init(avr, &mcu->timer0);
	avr_timer_init(avr, &mcu->timer1);
	avr_timer_init(avr, &mcu->timer2);
	avr_adc_connect_trigger(&mcu->adc, 1, &mcu->acomp.ac);
	avr_adc_connect_trigger(&mcu->adc, 2, &mcu->extint.eint[0].vector);
	avr_adc_connect_trigger(&mcu->adc, 3, &mcu->timer0.comp[AVR_TIMER_COMPA].interrupt);
	avr_adc_connect_trigger(&mcu->adc, 4, &mcu->timer0.overflow);
	avr_adc_connect_trigger(&mcu->adc, 5, &mcu->timer1.comp[AVR_TIMER_COMPB].interrupt);
	avr_adc_connect_trigger(&mcu->adc, 6, &mcu->timer1.overflow);
	avr_adc_connect_trigger(&mcu->adc, 7, &mcu->timer1.icr);
	avr_spi_init(avr, &mcu->spi);
	avr_twi_init(avr, &mcu->twi);
	avr->sleep_can_wake = mx8_sleep_can_wake;
	avr->sleep_gate = mx8_sleep_gate;
	avr_register_io_write(avr, avr->sleep_register, mx8_sleep_register_write, NULL);
	avr_register_io_write(avr, mcu->timer0.disabled.reg, mx8_prr_write, mcu);
	avr_register_io_write(avr, mcu->tsm.reg, mx8_gtccr_write, mcu);
}

void mx8_reset(struct avr_t * avr)
{
//	struct mcu_t * mcu = (struct mcu_t*)avr;
}
