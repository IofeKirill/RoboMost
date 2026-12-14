/*
	avr_eeprom.c

	IO module that simulates the AVR EEProm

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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "avr_eeprom.h"
#include "avr_flash.h"

static avr_cycle_count_t avr_eempe_clear(struct avr_t * avr, avr_cycle_count_t when, void * param)
{
	avr_eeprom_t * p = (avr_eeprom_t *)param;
	avr_regbit_clear(p->io.avr, p->eempe);
	return 0;
}

static avr_cycle_count_t avr_eeprom_complete(struct avr_t * avr, avr_cycle_count_t when, void * param)
{
	avr_eeprom_t * p = (avr_eeprom_t *)param;
	p->eeprom[p->pending_address] = p->pending_value;
	p->programming = 0;
	avr_regbit_clear(avr, p->eepe);
	avr_flash_eeprom_busy_changed(avr, 0);
	avr_raise_interrupt(avr, &p->ready);
	return 0;
}

static void avr_eeprom_schedule(avr_t *avr, avr_eeprom_t *p)
{
	// simavr's timer queue uses CPU cycles; the programming operation uses
	// fixed oscillator time and keeps its unrounded tick remainder.
	p->programming_cycle = avr->cycle;
	const avr_cycle_count_t cycles = (p->programming_ticks + p->clock_divider - 1) / p->clock_divider;
	avr_cycle_timer_register(avr, cycles, avr_eeprom_complete, p);
}

static void avr_eeprom_set_clock(avr_t *avr, avr_eeprom_t *p, const avr_eeprom_clock_t *clock)
{
	const uint16_t old_divider = p->clock_divider;
	p->oscillator_hz = clock->oscillator_hz;
	p->clock_divider = clock->divider;
	if (!p->programming || old_divider == p->clock_divider) return;

	const avr_cycle_count_t elapsed = avr->cycle - p->programming_cycle;
	avr_cycle_timer_cancel(avr, avr_eeprom_complete, p);
	if (elapsed >= (p->programming_ticks + old_divider - 1) / old_divider) {
		avr_eeprom_complete(avr, avr->cycle, p);
	} else {
		p->programming_ticks -= elapsed * old_divider;
		avr_eeprom_schedule(avr, p);
	}
}

static void avr_eeprom_ready_return(struct avr_irq_t *irq, uint32_t value, void *param)
{
	avr_eeprom_t *p = (avr_eeprom_t *)param;
	if (!value && !p->programming && avr_regbit_get(p->io.avr, p->ready.enable))
		avr_raise_interrupt(p->io.avr, &p->ready);
}

static void avr_eeprom_reset(struct avr_io_t *io)
{
	avr_eeprom_t *p = (avr_eeprom_t *)io;
	if (p->programming) {
		avr_cycle_timer_cancel(io->avr, avr_eeprom_complete, p);
		p->eeprom[p->pending_address] = p->pending_value;
		p->programming = 0;
	}
}

static void avr_eeprom_write(avr_t * avr, avr_io_addr_t addr, uint8_t v, void * param)
{
	avr_eeprom_t * p = (avr_eeprom_t *)param;
	const uint8_t eepe = p->eepe.mask << p->eepe.bit;
	const uint8_t eempe = p->eempe.mask << p->eempe.bit;
	const uint8_t eere = p->eere.mask << p->eere.bit;
	const uint8_t eepm = (p->eepm[0].mask << p->eepm[0].bit) | (p->eepm[1].mask << p->eepm[1].bit);
	const uint8_t previous = avr->data[addr];
	if (p->programming) {
		// EEPE and EEPM remain latched, and EEPROM reads are ignored while busy.
		avr_core_watch_write(avr, addr, (v & ~(eepe | eempe | eere | eepm)) | (previous & eepm) | eepe);
		return;
	}

	const int start = (previous & eempe) && (v & eepe) && !avr_flash_programming_busy(avr);
	const int unlock = !(previous & eempe) && (v & eempe) && !(v & eepe);
	avr_core_watch_write(avr, addr, v & ~(eepe | eere | eempe));

	uint16_t ee_addr = avr->data[p->r_eearl];
	if (p->r_eearh) ee_addr |= (uint16_t)avr->data[p->r_eearh] << 8;
	ee_addr &= p->size - 1;
	if (start) {
		const uint8_t mode = avr_regbit_get(avr, p->eepm[0]) | (avr_regbit_get(avr, p->eepm[1]) << 1);
		if (mode == 3) return;
		p->pending_address = ee_addr;
		p->pending_value = mode == 1 ? 0xff : avr->data[p->r_eedr];
		if (mode == 2) p->pending_value &= p->eeprom[ee_addr];
		p->programming = 1;
		avr_cycle_timer_cancel(avr, avr_eempe_clear, p);
		avr_regbit_set(avr, p->eepe);
		avr_flash_eeprom_busy_changed(avr, 1);
		avr_clear_interrupt(avr, &p->ready);
		const uint32_t oscillator_hz = p->oscillator_hz ? p->oscillator_hz : avr->frequency;
		const uint32_t duration_usec = mode == 0 ? 3400 : 1800;
		p->programming_ticks = ((avr_cycle_count_t)oscillator_hz * duration_usec + 999999) / 1000000;
		avr_eeprom_schedule(avr, p);
		avr->cycle += 2;
		return;
	}
	if (unlock) {
		avr_regbit_set(avr, p->eempe);
		avr_cycle_timer_register(avr, 4, avr_eempe_clear, p);
	} else if ((previous & v & eempe) && !(v & eepe)) {
		avr_regbit_set(avr, p->eempe);
	}
	if (v & eere) {
		avr->data[p->r_eedr] = p->eeprom[ee_addr];
		avr->cycle += 4;
	}
	if (avr_regbit_get(avr, p->ready.enable))
		avr_raise_interrupt(avr, &p->ready);
}

static int avr_eeprom_ioctl(struct avr_io_t * port, uint32_t ctl, void * io_param)
{
	avr_eeprom_t * p = (avr_eeprom_t *)port;
	int res = -1;

	switch(ctl) {
		case AVR_IOCTL_EEPROM_CLOCK: {
			const avr_eeprom_clock_t * clock = (const avr_eeprom_clock_t*)io_param;
			if (!clock || !clock->oscillator_hz || !clock->divider) return -2;
			avr_eeprom_set_clock(port->avr, p, clock);
			res = 0;
		}	break;
		case AVR_IOCTL_EEPROM_SET: {
			avr_eeprom_desc_t * desc = (avr_eeprom_desc_t*)io_param;
			if (!desc || !desc->size || !desc->ee || desc->offset > p->size ||
					desc->size > (uint32_t)(p->size - desc->offset)) {
				AVR_LOG(port->avr, LOG_WARNING, "EEPROM: %s: AVR_IOCTL_EEPROM_SET Invalid argument\n",
						__FUNCTION__);
				return -2;
			}
			memcpy(p->eeprom + desc->offset, desc->ee, desc->size);
			res = 0;
			AVR_LOG(port->avr, LOG_TRACE, "EEPROM: %s: AVR_IOCTL_EEPROM_SET Loaded %d at offset %d\n",
					__FUNCTION__, desc->size, desc->offset);
		}	break;
		case AVR_IOCTL_EEPROM_GET: {
			avr_eeprom_desc_t * desc = (avr_eeprom_desc_t*)io_param;
			if (!desc || desc->offset > p->size || desc->size > (uint32_t)(p->size - desc->offset)) {
				AVR_LOG(port->avr, LOG_WARNING, "EEPROM: %s: AVR_IOCTL_EEPROM_GET Invalid argument\n",
						__FUNCTION__);
				return -2;
			}
			if (desc->ee)
				memcpy(desc->ee, p->eeprom + desc->offset, desc->size);
			else	// allow to get access to the read data, for gdb support
				desc->ee = p->eeprom + desc->offset;
			res = 0;
		}	break;
	}
	
	return res;
}

static void avr_eeprom_dealloc(struct avr_io_t * port)
{
	avr_eeprom_t * p = (avr_eeprom_t *)port;
	if (p->eeprom)
		free(p->eeprom);
	p->eeprom = NULL;
}

static	avr_io_t	_io = {
	.kind = "eeprom",
	.ioctl = avr_eeprom_ioctl,
	.reset = avr_eeprom_reset,
	.dealloc = avr_eeprom_dealloc,
};

void avr_eeprom_init(avr_t * avr, avr_eeprom_t * p)
{
	p->io = _io;
//	printf("%s init (%d bytes) EEL/H:%02x/%02x EED=%02x EEC=%02x\n",
//			__FUNCTION__, p->size, p->r_eearl, p->r_eearh, p->r_eedr, p->r_eecr);

	p->eeprom = malloc(p->size);
	memset(p->eeprom, 0xff, p->size);
	p->clock_divider = 1;
	
	avr_register_io(avr, &p->io);
	avr_register_vector(avr, &p->ready);
	avr_irq_register_notify(p->ready.irq + AVR_INT_IRQ_RUNNING, avr_eeprom_ready_return, p);

	avr_register_io_write(avr, p->r_eecr, avr_eeprom_write, p);
}

