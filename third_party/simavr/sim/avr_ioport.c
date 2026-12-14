/*
	avr_ioport.c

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
#include <string.h>
#include "avr_ioport.h"

#define AVR_IOCTL_IOPORT_GETPIN_REGBIT AVR_IOCTL_DEF('i','o','b','r')
#define AVR_IOCTL_IOPORT_GETPIN(_name) AVR_IOCTL_DEF('i','o','b',(_name))

typedef struct avr_ioport_pin_lookup_t {
	avr_regbit_t bit;
	avr_ioport_pin_t pin;
} avr_ioport_pin_lookup_t;

static void
avr_ioport_drive_state(const avr_ioport_t *p, uint8_t *enable, uint8_t *levels)
{
	const uint8_t *data = p->io.avr->data;
	uint8_t ddr = data[p->r_ddr];
	*enable = ddr;
	*levels = data[p->r_port];
	for (int i = 0; i < AVR_IOPORT_OVERRIDE_COUNT; ++i) {
		uint8_t mask = p->override[i].active;
		*enable = (*enable & ~mask) |
				(((ddr & ~p->override[i].input) | p->override[i].output) & mask);
		*levels = (*levels & ~mask) | (p->override[i].levels & mask);
	}
}

static uint8_t
avr_ioport_pullups(avr_ioport_t *p, uint8_t output_enable)
{
	avr_t *avr = p->io.avr;
	return avr_regbit_get(avr, p->pud) ? 0 : avr->data[p->r_port] & ~output_enable;
}

static uint8_t
avr_ioport_digital_disabled(avr_ioport_t *p)
{
	return p->r_didr ?
			(p->io.avr->data[p->r_didr] & p->didr_mask) << p->didr_shift : 0;
}

static void
avr_ioport_set_level(avr_ioport_t *p, uint8_t mask, uint8_t level)
{
	uint8_t before = p->levels;
	p->levels = level ? before | mask : before & ~mask;
	if (before == p->levels || !p->r_pcint || (avr_ioport_digital_disabled(p) & mask))
		return;

	avr_t *avr = p->io.avr;
	int enabled = avr->data[p->r_pcint];
	if (p->pcint.mask)
		enabled &= p->pcint.mask;
	if (p->pcint.shift > 0)
		enabled <<= p->pcint.shift;
	else if (p->pcint.shift < 0)
		enabled >>= -p->pcint.shift;
	if (enabled & mask)
		avr_raise_interrupt(avr, &p->pcint);
}

static void
avr_ioport_publish_pin(avr_ioport_t *p, uint8_t bit, uint8_t drive_enable,
		uint8_t drive_levels, uint8_t pullups)
{
	uint8_t mask = 1 << bit;
	uint8_t level = pullups & mask;
	if (drive_enable & mask)
		level = drive_levels & mask;
	else if (p->input_driven & mask)
		level = p->input_levels & mask;
	else if (p->external.pull_mask & mask)
		level = p->external.pull_value & mask;

	avr_ioport_set_level(p, mask, level);
	uint8_t updating = p->updating_pin;
	p->updating_pin |= mask;
	avr_raise_irq(p->io.irq + bit, !!level);
	p->updating_pin = updating;
}

static void
avr_ioport_refresh_pin(avr_ioport_pin_t pin)
{
	avr_ioport_t *p = pin.port;
	uint8_t enable, levels;
	avr_ioport_drive_state(p, &enable, &levels);
	uint8_t pullups = avr_ioport_pullups(p, enable);
	for (uint8_t bit = 0; bit < 8; ++bit)
		if (pin.mask & (1 << bit))
			avr_ioport_publish_pin(p, bit, enable, levels, pullups);
	avr_raise_irq(p->io.irq + IOPORT_IRQ_PIN_ALL, p->levels);
	avr_raise_irq(p->io.irq + IOPORT_IRQ_PULLUP, pullups);
	avr_raise_irq(p->io.irq + IOPORT_IRQ_OUTPUT_ENABLE, enable);
}

avr_ioport_pin_t
avr_ioport_getpin(avr_t *avr, avr_regbit_t bit)
{
	avr_ioport_pin_lookup_t request = {.bit = bit};
	if (bit.reg)
		avr_ioctl(avr, AVR_IOCTL_IOPORT_GETPIN_REGBIT, &request);
	return request.pin;
}

avr_ioport_pin_t
avr_ioport_get_named_pin(avr_t *avr, char port, uint8_t bit)
{
	avr_ioport_pin_t pin = {0};
	if (bit < 8) {
		pin.mask = 1 << bit;
		avr_ioctl(avr, AVR_IOCTL_IOPORT_GETPIN(port), &pin);
	}
	return pin;
}

void
avr_ioport_override(avr_ioport_pin_t pin, unsigned source, uint8_t enabled,
		uint8_t level, enum avr_ioport_direction direction)
{
	avr_ioport_t *p = pin.port;
	if (!p || source >= AVR_IOPORT_OVERRIDE_COUNT)
		return;

	uint8_t mask = pin.mask;
	uint8_t active = enabled ? mask : 0;
	uint8_t levels = active && level ? mask : 0;
	uint8_t input = direction == AVR_IOPORT_DIRECTION_INPUT ? active : 0;
	uint8_t output = direction == AVR_IOPORT_DIRECTION_OUTPUT ? active : 0;
	if ((p->override[source].active & mask) == active &&
			(p->override[source].levels & mask) == levels &&
			(p->override[source].input & mask) == input &&
			(p->override[source].output & mask) == output)
		return;
	p->override[source].active = (p->override[source].active & ~mask) | active;
	p->override[source].levels = (p->override[source].levels & ~mask) | levels;
	p->override[source].input = (p->override[source].input & ~mask) | input;
	p->override[source].output = (p->override[source].output & ~mask) | output;
	avr_ioport_refresh_pin(pin);
}

uint8_t
avr_ioport_level(avr_ioport_pin_t pin)
{
	return pin.port && (pin.port->levels & pin.mask);
}

uint8_t
avr_ioport_is_output(avr_ioport_pin_t pin)
{
	if (!pin.port)
		return 0;
	uint8_t enable, levels;
	avr_ioport_drive_state(pin.port, &enable, &levels);
	return !!(enable & pin.mask);
}

void
avr_ioport_drive_input(avr_ioport_pin_t pin, uint8_t driven, uint8_t level)
{
	avr_ioport_t *p = pin.port;
	if (!p)
		return;
	uint8_t mask = driven ? pin.mask : 0;
	uint8_t levels = driven && level ? pin.mask : 0;
	if ((p->input_driven & pin.mask) == mask && (p->input_levels & pin.mask) == levels)
		return;
	p->input_driven = (p->input_driven & ~pin.mask) | mask;
	p->input_levels = (p->input_levels & ~pin.mask) | levels;
	avr_ioport_refresh_pin(pin);
}

static uint8_t
avr_ioport_read(
		struct avr_t * avr,
		avr_io_addr_t addr,
		void * param)
{
	avr_ioport_t * p = (avr_ioport_t *)param;
	avr->data[addr] = p->levels & ~avr_ioport_digital_disabled(p);
	uint8_t v = avr_core_watch_read(avr, addr);
	avr_raise_irq(p->io.irq + IOPORT_IRQ_REG_PIN, v);

	return v;
}

static void
avr_ioport_update_irqs(
		avr_ioport_t * p)
{
	avr_t * avr = p->io.avr;
	avr_ioport_refresh_pin((avr_ioport_pin_t){p, 0xff});

	// if IRQs are registered on the PORT register (for example, VCD dumps) send
	// those as well
	avr_io_addr_t port_io = AVR_DATA_TO_IO(p->r_port);
	if (avr->io[port_io].irq) {
		avr_raise_irq(avr->io[port_io].irq + AVR_IOMEM_IRQ_ALL, avr->data[p->r_port]);
		for (int i = 0; i < 8; i++)
			avr_raise_irq(avr->io[port_io].irq + i, (avr->data[p->r_port] >> i) & 1);
 	}
}

static void
avr_ioport_write(
		struct avr_t * avr,
		avr_io_addr_t addr,
		uint8_t v,
		void * param)
{
	avr_ioport_t * p = (avr_ioport_t *)param;

	avr_core_watch_write(avr, addr, v);
	avr_raise_irq(p->io.irq + IOPORT_IRQ_REG_PORT, v);
	avr_ioport_update_irqs(p);
}

/*
 * This is a reasonably new behaviour for the io-ports. Writing 1's to the PIN register
 * toggles the PORT equivalent bit (regardless of direction
 */
static void
avr_ioport_pin_write(
		struct avr_t * avr,
		avr_io_addr_t addr,
		uint8_t v,
		void * param)
{
	avr_ioport_t * p = (avr_ioport_t *)param;

	avr_ioport_write(avr, p->r_port, avr->data[p->r_port] ^ v, param);
}

/*
 * This is a the callback for the DDR register. There is nothing much to do here, apart
 * from triggering an IRQ in case any 'client' code is interested in the information,
 * and restoring all PIN bits marked as output to PORT values.
 */
static void
avr_ioport_ddr_write(
		struct avr_t * avr,
		avr_io_addr_t addr,
		uint8_t v,
		void * param)
{
	avr_ioport_t * p = (avr_ioport_t *)param;

	avr_core_watch_write(avr, addr, v);
	avr_raise_irq(p->io.irq + IOPORT_IRQ_DIRECTION_ALL, v);

	avr_ioport_update_irqs(p);
}

/*
 * this is our "main" pin change callback, it can be triggered by either the
 * AVR code, or any external piece of code that see fit to do it.
 * Either way, this will raise pin change interrupts, if needed
 */
void
avr_ioport_irq_notify(
		struct avr_irq_t * irq,
		uint32_t value,
		void * param)
{
	avr_ioport_t * p = (avr_ioport_t *)param;
	uint8_t mask = 1 << irq->irq;
	if (p->updating_pin & mask)
		return;
	avr_ioport_pin_t pin = {p, mask};
	if (!avr_ioport_is_output(pin))
		avr_ioport_drive_input(pin, !(irq->flags & IRQ_FLAG_FLOATING), !!value);
}

static void
avr_ioport_reset(
		avr_io_t * port)
{
	avr_ioport_t * p = (avr_ioport_t *)port;
	memset(p->override, 0, sizeof(p->override));
	for (int i = 0; i < IOPORT_IRQ_PIN_ALL; i++)
		avr_irq_register_notify(p->io.irq + i, avr_ioport_irq_notify, p);
	avr_ioport_refresh_pin((avr_ioport_pin_t){p, 0xff});
}

static void
avr_ioport_pud_changed(avr_irq_t *irq, uint32_t value, void *param)
{
	avr_ioport_t *p = (avr_ioport_t *)param;
	(void)irq;
	(void)value;
	avr_ioport_refresh_pin((avr_ioport_pin_t){p, 0xff});
}

static int
avr_ioport_ioctl(
		struct avr_io_t * port,
		uint32_t ctl,
		void * io_param)
{
	avr_ioport_t * p = (avr_ioport_t *)port;
	avr_t * avr = p->io.avr;
	int res = -1;

	// all IOCTls require some sort of valid parameter, bail if not
	if (!io_param)
		return -1;

	switch(ctl) {
		case AVR_IOCTL_IOPORT_GETPIN_REGBIT: {
			avr_ioport_pin_lookup_t *request = (avr_ioport_pin_lookup_t *)io_param;
			avr_regbit_t bit = request->bit;
			if (bit.reg != p->r_port && bit.reg != p->r_pin && bit.reg != p->r_ddr)
				return -1;
			request->pin = (avr_ioport_pin_t){p, bit.mask << bit.bit};
			return 0;
		}
		case AVR_IOCTL_IOPORT_GETIRQ_REGBIT: {
			avr_ioport_getirq_t * r = (avr_ioport_getirq_t*)io_param;

			if (r->bit.reg == p->r_port || r->bit.reg == p->r_pin || r->bit.reg == p->r_ddr) {
				// it's us ! check the special case when the "all pins" irq is requested
				int o = 0;
				if (r->bit.mask == 0xff)
					r->irq[o++] = &p->io.irq[IOPORT_IRQ_PIN_ALL];
				else {
					// otherwise fill up the ones needed
					for (int bi = 0; bi < 8; bi++)
						if (r->bit.mask & (1 << bi))
							r->irq[o++] = &p->io.irq[r->bit.bit + bi];
				}
				if (o < 8)
					r->irq[o] = NULL;
				return o;
			}
		}	break;
		default: {
			if (ctl == AVR_IOCTL_IOPORT_GETPIN(p->name)) {
				((avr_ioport_pin_t *)io_param)->port = p;
				return 0;
			}
			/*
			 * Return the port state if the IOCTL matches us.
			 */
			if (ctl == AVR_IOCTL_IOPORT_GETSTATE(p->name)) {
				uint8_t output_enable, output_levels;
				avr_ioport_drive_state(p, &output_enable, &output_levels);
				avr_ioport_state_t state = {
					.name = p->name,
					.port = avr->data[p->r_port],
					.ddr = avr->data[p->r_ddr],
					.pin = p->levels,
					.output_enable = output_enable,
					.pullups = avr_ioport_pullups(p, output_enable),
				};
				if (io_param)
					*((avr_ioport_state_t*)io_param) = state;
				res = 0;
			}
			/*
			 * Set the default IRQ values when pin is set as input
			 */
			if (ctl == AVR_IOCTL_IOPORT_SET_EXTERNAL(p->name)) {
				avr_ioport_external_t * m = (avr_ioport_external_t*)io_param;
				p->external.pull_mask = m->mask;
				p->external.pull_value = m->value;
				avr_ioport_refresh_pin((avr_ioport_pin_t){p, 0xff});
				res = 0;
			}
		}
	}

	return res;
}

static const char * irq_names[IOPORT_IRQ_COUNT] = {
	[IOPORT_IRQ_PIN0] = "=pin0",
	[IOPORT_IRQ_PIN1] = "=pin1",
	[IOPORT_IRQ_PIN2] = "=pin2",
	[IOPORT_IRQ_PIN3] = "=pin3",
	[IOPORT_IRQ_PIN4] = "=pin4",
	[IOPORT_IRQ_PIN5] = "=pin5",
	[IOPORT_IRQ_PIN6] = "=pin6",
	[IOPORT_IRQ_PIN7] = "=pin7",
	[IOPORT_IRQ_PIN_ALL] = "8=all",
	[IOPORT_IRQ_DIRECTION_ALL] = "8>ddr",
	[IOPORT_IRQ_REG_PORT] = "8>port",
	[IOPORT_IRQ_REG_PIN] = "8>pin",
	[IOPORT_IRQ_PULLUP] = "8>pullup",
	[IOPORT_IRQ_OUTPUT_ENABLE] = "8>output_enable",
};

static	avr_io_t	_io = {
	.kind = "port",
	.reset = avr_ioport_reset,
	.ioctl = avr_ioport_ioctl,
	.irq_names = irq_names,
};

void avr_ioport_init(avr_t * avr, avr_ioport_t * p)
{
	if (!p->r_port) {
		printf("skipping PORT%c for core %s\n", p->name, avr->mmcu);
		return;
	}
	p->io = _io;
//	printf("%s PIN%c 0x%02x DDR%c 0x%02x PORT%c 0x%02x\n", __FUNCTION__,
//		p->name, p->r_pin,
//		p->name, p->r_ddr,
//		p->name, p->r_port);

	avr_register_io(avr, &p->io);
	avr_register_vector(avr, &p->pcint);
	avr_register_interrupt_flags(avr, p->pcint.raised.reg);
	// allocate this module's IRQ
	avr_io_setirqs(&p->io, AVR_IOCTL_IOPORT_GETIRQ(p->name), IOPORT_IRQ_COUNT, NULL);

	for (int i = 0; i < IOPORT_IRQ_COUNT; i++)
		p->io.irq[i].flags |= IRQ_FLAG_FILTERED;

	avr_register_io_write(avr, p->r_port, avr_ioport_write, p);
	avr_register_io_read(avr, p->r_pin, avr_ioport_read, p);
	avr_register_io_write(avr, p->r_pin, avr_ioport_pin_write, p);
	avr_register_io_write_one_mask(avr, p->r_pin, 0xff);
	avr_register_io_write(avr, p->r_ddr, avr_ioport_ddr_write, p);
	if (p->pud.reg)
		avr_irq_register_notify(avr_iomem_getirq(avr, p->pud.reg, NULL, p->pud.bit),
				avr_ioport_pud_changed, p);
}
