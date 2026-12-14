/*
	avr_extint.c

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
#include "avr_extint.h"
#include "avr_ioport.h"

typedef struct avr_extint_poll_context_t {
	uint32_t	eint_no; // index of particular interrupt source we are monitoring
	avr_extint_t *extint;
} avr_extint_poll_context_t;

static void avr_extint_refresh_level_poll(avr_extint_t *p, uint32_t index);

static uint8_t avr_extint_level_active(avr_extint_t *p, uint32_t index)
{
	avr_t *avr = p->io.avr;
	if (!p->eint[index].port_ioctl || !p->eint[index].isc[1].reg ||
			!p->eint[index].strict_lvl_trig ||
			!avr_regbit_get(avr, p->eint[index].vector.enable) ||
			avr_regbit_get_array(avr, p->eint[index].isc, 2) != 0)
		return 0;
	avr_ioport_state_t state;
	if (avr_ioctl(avr, AVR_IOCTL_IOPORT_GETSTATE(p->eint[index].port_ioctl & 0xff), &state) < 0)
		return 0;
	return !((state.pin >> p->eint[index].port_pin) & 1);
}

static avr_cycle_count_t avr_extint_poll_level_trig(
		struct avr_t * avr,
		avr_cycle_count_t when,
		void * param)
{
	avr_extint_poll_context_t *poll = (avr_extint_poll_context_t *)param;
	avr_extint_t * p = (avr_extint_t *)poll->extint;

	if (!avr_extint_level_active(p, poll->eint_no))
		goto terminate_poll;

	if (avr->sreg[S_I]) {
		// A flag may have been raised while masked without being queued. Once
		// enabled, the held LOW level must still schedule the interrupt.
		if (!p->eint[poll->eint_no].vector.pending)
			avr_raise_interrupt(avr, &p->eint[poll->eint_no].vector);
	}

	return when+1;

terminate_poll:
	p->eint[poll->eint_no].level_poll = NULL;
	free(poll);
	return 0;
}

static void avr_extint_stop_level_poll(avr_extint_t *p, uint32_t index)
{
	avr_extint_poll_context_t *poll = p->eint[index].level_poll;
	if (!poll)
		return;
	avr_cycle_timer_cancel(p->io.avr, avr_extint_poll_level_trig, poll);
	p->eint[index].level_poll = NULL;
	free(poll);
}

static void avr_extint_refresh_level_poll(avr_extint_t *p, uint32_t index)
{
	if (!avr_extint_level_active(p, index)) {
		avr_extint_stop_level_poll(p, index);
		return;
	}
	if (p->eint[index].level_poll)
		return;
	avr_extint_poll_context_t *poll = malloc(sizeof(*poll));
	if (!poll)
		return;
	poll->eint_no = index;
	poll->extint = p;
	p->eint[index].level_poll = poll;
	avr_cycle_timer_register(p->io.avr, 1, avr_extint_poll_level_trig, poll);
}

// Called after firmware reads/writes EIMSK or sense-control registers. An
// already-LOW input must rearm on enable even without a new GPIO transition.
static void avr_extint_control_notify(struct avr_irq_t *irq, uint32_t value, void *param)
{
	(void)irq; (void)value;
	avr_extint_t *p = param;
	for (uint32_t i = 0; i < EXTINT_COUNT; ++i)
		if (p->eint[i].port_ioctl && p->eint[i].isc[1].reg)
			avr_extint_refresh_level_poll(p, i);
}

static avr_extint_t * avr_extint_get(avr_t * avr)
{
	if (!avr)
		return NULL;
	avr_io_t * periferal = avr->io_port;
	while (periferal) {
		if (!strcmp(periferal->kind, "extint")) {
			return (avr_extint_t *)periferal;
		}
		periferal = periferal->next;
	}
	return NULL;
}

static inline uint8_t avr_extint_exists(avr_extint_t *extint, int8_t extint_no)
{
	return (extint_no < EXTINT_COUNT) && (extint->eint[extint_no].port_ioctl);
}

/**
 * @brief avr_extint_is_strict_lvl_trig
 * @param avr
 * @param extint_no: an ext interrupt number, e.g. 0 or 1 (corresponds to INT0 or INT1)
 * @return -1 if irrelevant extint_no given, strict
 * level triggering flag otherwise.
 */
int avr_extint_is_strict_lvl_trig(avr_t * avr, uint8_t extint_no)
{
	avr_extint_t *p = avr_extint_get(avr);
	if (!p || !avr_extint_exists(p, extint_no))
		return -1;
	if (!p->eint[extint_no].isc[1].reg)
		return -1; // this is edge-only triggered interrupt
	return p->eint[extint_no].strict_lvl_trig;
}

/**
 * @brief avr_extint_set_strict_lvl_trig
 * @param avr
 * @param extint_no: an ext interrupt number, e.g. 0 or 1 (corresponds to INT0 or INT1)
 * @param strict: new value for level triggering flag
 */
void avr_extint_set_strict_lvl_trig(avr_t * avr, uint8_t extint_no, uint8_t strict)
{
	avr_extint_t *p = avr_extint_get(avr);
	if (!p || !avr_extint_exists(p, extint_no))
		return;
	if (!p->eint[extint_no].isc[1].reg)
		return; // this is edge-only triggered interrupt
	p->eint[extint_no].strict_lvl_trig = strict;
	avr_extint_refresh_level_poll(p, extint_no);
}

static void avr_extint_irq_notify(struct avr_irq_t * irq, uint32_t value, void * param)
{
	avr_extint_t * p = (avr_extint_t *)param;
	avr_t * avr = p->io.avr;

	int up = !irq->value && value;
	int down = irq->value && !value;

	// ?? uint8_t isc_bits = p->eint[irq->irq + 1].isc->reg ? 2 : 1;
	uint8_t isc_bits = p->eint[irq->irq].isc[1].reg ? 2 : 1;
	uint8_t mode = avr_regbit_get_array(avr, p->eint[irq->irq].isc, isc_bits);

	// Asynchronous interrupts, eg int2 in m16, m32 etc. support only down/up
	if (isc_bits == 1)
		mode +=2;
	// On the 328P the INT0/INT1 edge detector requires the synchronous I/O clock.
	if (mode && avr->sleep_register && avr->state == cpu_Sleeping &&
		avr->sleep_mode && !avr->wake_cycle)
		return;

	switch (mode) {
		case 0: // Level triggered (low level) interrupt
			{
				/**
				  Datasheet excerpt:
					>When the external interrupt is enabled and is configured as level triggered (only INT0/INT1),
					>the interrupt will trigger as long as the pin is held low.
					Thus we have to query the pin value continiously while it's held low and try to trigger the interrupt.
					This can be expensive, so avr_extint_set_strict_lvl_trig function provisioned to allow the user
					to turn this feature off. In this case bahaviour will be similar to the falling edge interrupt.
				 */
				if (!value) {
					if (avr->sreg[S_I]) {
						if (!p->eint[irq->irq].vector.pending)
							avr_raise_interrupt(avr, &p->eint[irq->irq].vector);
					}
				}
				avr_extint_refresh_level_poll(p, irq->irq);
			}
			break;
		case 1: // Toggle-triggered interrupt
			if (up || down)
				avr_raise_interrupt(avr, &p->eint[irq->irq].vector);
			break;
		case 2: // Falling edge triggered
			if (down)
				avr_raise_interrupt(avr, &p->eint[irq->irq].vector);
			break;
		case 3: // Rising edge trigggerd
			if (up)
				avr_raise_interrupt(avr, &p->eint[irq->irq].vector);
			break;
	}
}

static void avr_extint_reset(avr_io_t * port)
{
	avr_extint_t * p = (avr_extint_t *)port;

	for (int i = 0; i < EXTINT_COUNT; i++) {
		avr_extint_stop_level_poll(p, i);
		avr_irq_register_notify(p->io.irq + i, avr_extint_irq_notify, p);

		if (p->eint[i].port_ioctl) {
			if (p->eint[i].isc[1].reg) // level triggering available
				p->eint[i].strict_lvl_trig = 1; // turn on repetitive level triggering by default
			if (p->eint[i].isc[1].reg) {
				avr_io_addr_t registers[] = { p->eint[i].vector.enable.reg,
					p->eint[i].isc[0].reg, p->eint[i].isc[1].reg };
				for (uint32_t r = 0; r < sizeof(registers)/sizeof(registers[0]); ++r)
					if (registers[r]) {
						avr_irq_t *control = avr_iomem_getirq(p->io.avr, registers[r], NULL, AVR_IOMEM_IRQ_ALL);
						avr_irq_register_notify(control, avr_extint_control_notify, p);
					}
			}
			avr_irq_t * irq = avr_io_getirq(p->io.avr,
					p->eint[i].port_ioctl, p->eint[i].port_pin);

			avr_connect_irq(irq, p->io.irq + i);
		}
	}
}

static void avr_extint_dealloc(avr_io_t *port)
{
	avr_extint_t *p = (avr_extint_t *)port;
	for (uint32_t i = 0; i < EXTINT_COUNT; ++i)
		avr_extint_stop_level_poll(p, i);
}

static const char * irq_names[EXTINT_COUNT] = {
	[EXTINT_IRQ_OUT_INT0] = "<int0",
	[EXTINT_IRQ_OUT_INT1] = "<int1",
	[EXTINT_IRQ_OUT_INT2] = "<int2",
	[EXTINT_IRQ_OUT_INT3] = "<int3",
	[EXTINT_IRQ_OUT_INT4] = "<int4",
	[EXTINT_IRQ_OUT_INT5] = "<int5",
	[EXTINT_IRQ_OUT_INT6] = "<int6",
	[EXTINT_IRQ_OUT_INT7] = "<int7",
};

static	avr_io_t	_io = {
	.kind = "extint",
	.reset = avr_extint_reset,
	.dealloc = avr_extint_dealloc,
	.irq_names = irq_names,
};

void avr_extint_init(avr_t * avr, avr_extint_t * p)
{
	p->io = _io;

	avr_register_io(avr, &p->io);
	for (int i = 0; i < EXTINT_COUNT; i++) {
		avr_register_vector(avr, &p->eint[i].vector);
		avr_register_interrupt_flags(avr, p->eint[i].vector.raised.reg);
	}

	// allocate this module's IRQ
	avr_io_setirqs(&p->io, AVR_IOCTL_EXTINT_GETIRQ(), EXTINT_COUNT, NULL);
}

