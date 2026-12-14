/*
	avr_spi.c

	Copyright 2008, 2009 Michel Pollet <buserror@gmail.com>
	Modified 2020 by VintagePC <https://github.com/vintagepc> to support clock divisors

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
#include "avr_spi.h"

enum { SPI_OFF, SPI_MASTER, SPI_SLAVE };

static void spi_pin(avr_ioport_pin_t pin, uint8_t enabled, uint8_t level,
		enum avr_ioport_direction direction)
{
	avr_ioport_override(pin, AVR_IOPORT_OVERRIDE_SPI, enabled, level, direction);
}

static unsigned spi_bit(const avr_spi_t *p, unsigned index)
{
	return p->lsb_first ? index : 7 - index;
}

static void spi_drive_data(avr_spi_t *p, unsigned index)
{
	const uint8_t value = (p->tx_shift >> spi_bit(p, index)) & 1;
	if (p->mode == SPI_MASTER) {
		p->mosi_level = value;
		spi_pin(p->mosi, 1, value, AVR_IOPORT_DIRECTION_LATCH);
	} else {
		spi_pin(p->miso, 1, value, AVR_IOPORT_DIRECTION_LATCH);
	}
}

static void spi_load_shift_register(avr_spi_t *p)
{
	avr_t *avr = p->io.avr;
	p->phase = avr_regbit_get(avr, p->cpha);
	p->polarity = avr_regbit_get(avr, p->cpol);
	p->lsb_first = avr_regbit_get(avr, p->dord);
	p->tx_shift = p->tx_buffer;
	p->rx_shift = p->edge = 0;
	if (!p->phase)
		spi_drive_data(p, 0);
}

static void spi_shift_edge(avr_spi_t *p, uint8_t level)
{
	const uint8_t leading = level != p->polarity;
	const unsigned index = p->edge / 2;
	const avr_ioport_pin_t input = p->mode == SPI_MASTER ? p->miso : p->mosi;
	if (leading != p->phase)
		p->rx_shift |= avr_ioport_level(input) << spi_bit(p, index);
	else if (leading || index < 7)
		spi_drive_data(p, index + !leading);
	++p->edge;
}

static void spi_complete(avr_spi_t *p)
{
	p->rx_buffer = p->rx_shift;
	p->busy = 0;
	avr_raise_interrupt(p->io.avr, &p->spi);
	avr_raise_irq(p->io.irq + SPI_IRQ_OUTPUT, p->tx_shift);
}

static avr_cycle_count_t spi_master_clock(avr_t *avr, avr_cycle_count_t when, void *param)
{
	(void)avr;
	avr_spi_t *p = param;
	if (p->mode != SPI_MASTER || !p->busy)
		return 0;
	p->sck_level ^= 1;
	spi_shift_edge(p, p->sck_level);
	spi_pin(p->sck, 1, p->sck_level, AVR_IOPORT_DIRECTION_LATCH);
	if (p->edge_observer.notify)
		p->edge_observer.notify(p->edge_observer.context, when);
	// Input feedback can take SS low and switch the peripheral into slave mode.
	if (p->mode != SPI_MASTER || !p->busy)
		return 0;
	if (p->edge < 16)
		return when + p->half_period;
	spi_complete(p);
	return 0;
}

static void spi_select(avr_spi_t *p, uint8_t selected)
{
	if (p->selected == selected)
		return;
	p->selected = selected;
	p->busy = 0;
	if (selected) {
		p->sck_level = avr_ioport_level(p->sck);
		spi_load_shift_register(p);
		if (p->phase)
			spi_pin(p->miso, 1, 0, AVR_IOPORT_DIRECTION_LATCH);
	} else {
		spi_pin(p->miso, 1, 0, AVR_IOPORT_DIRECTION_INPUT);
	}
}

static void spi_update_mode(avr_spi_t *p)
{
	if (p->updating)
		return;
	p->updating = 1;
	avr_t *avr = p->io.avr;
	const uint8_t enabled = avr_regbit_get(avr, p->spe) && !avr_regbit_get(avr, p->disabled);
	const uint8_t lost_master = enabled && avr_regbit_get(avr, p->mstr)
		&& p->ss.port && !(avr->data[p->ss.port->r_ddr] & p->ss.mask)
		&& !avr_ioport_level(p->ss);
	if (lost_master)
		avr_regbit_clear(avr, p->mstr);
	const uint8_t mode = !enabled ? SPI_OFF : avr_regbit_get(avr, p->mstr) ? SPI_MASTER : SPI_SLAVE;
	if (p->mode != mode) {
		if (p->mode == SPI_MASTER && p->busy)
			avr_cycle_timer_cancel(avr, spi_master_clock, p);
		p->busy = p->selected = 0;
		p->mode = mode;
		spi_pin(p->ss, mode == SPI_SLAVE, 0, AVR_IOPORT_DIRECTION_INPUT);
		spi_pin(p->miso, mode != SPI_OFF, 0, AVR_IOPORT_DIRECTION_INPUT);
		spi_pin(p->mosi, mode != SPI_OFF, p->mosi_level,
			mode == SPI_SLAVE ? AVR_IOPORT_DIRECTION_INPUT : AVR_IOPORT_DIRECTION_LATCH);
		p->sck_level = mode == SPI_MASTER ? avr_regbit_get(avr, p->cpol) : avr_ioport_level(p->sck);
		spi_pin(p->sck, mode != SPI_OFF, p->sck_level,
			mode == SPI_SLAVE ? AVR_IOPORT_DIRECTION_INPUT : AVR_IOPORT_DIRECTION_LATCH);
	}
	if (mode == SPI_SLAVE)
		spi_select(p, !avr_ioport_level(p->ss));
	else if (mode == SPI_MASTER && !p->busy) {
		p->sck_level = avr_regbit_get(avr, p->cpol);
		spi_pin(p->sck, 1, p->sck_level, AVR_IOPORT_DIRECTION_LATCH);
	}
	if (lost_master)
		avr_raise_interrupt(avr, &p->spi);
	p->updating = 0;
}

static void spi_ss_changed(avr_irq_t *irq, uint32_t value, void *param)
{
	(void)irq;
	(void)value;
	spi_update_mode(param);
}

static void spi_slave_clock(avr_irq_t *irq, uint32_t value, void *param)
{
	(void)irq;
	avr_spi_t *p = param;
	const uint8_t level = value & 1;
	if (p->updating || p->mode != SPI_SLAVE || !p->selected || p->sck_level == level)
		return;
	p->sck_level = level;
	if (!p->busy) {
		if (level == avr_regbit_get(p->io.avr, p->cpol))
			return;
		p->busy = 1;
		spi_load_shift_register(p);
	}
	spi_shift_edge(p, level);
	if (p->edge == 16) {
		spi_complete(p);
		spi_load_shift_register(p);
	}
}

static uint8_t spi_status_read(avr_t *avr, avr_io_addr_t addr, void *param)
{
	avr_spi_t *p = param;
	const uint8_t value = avr_core_watch_read(avr, addr);
	p->clear_flags |= value & ((1 << p->spi.raised.bit) | (1 << p->wcol.bit));
	return value;
}

static void spi_status_write(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_spi_t *p = param;
	const uint8_t writable = 1 << p->spr[2].bit;
	avr_core_watch_write(avr, addr, (avr->data[addr] & ~writable) | (value & writable));
}

static void spi_access_data(avr_spi_t *p)
{
	if (p->clear_flags & (1 << p->spi.raised.bit))
		avr_clear_interrupt(p->io.avr, &p->spi);
	if (p->clear_flags & (1 << p->wcol.bit))
		avr_regbit_clear(p->io.avr, p->wcol);
	p->clear_flags = 0;
}

static uint8_t spi_data_read(avr_t *avr, avr_io_addr_t addr, void *param)
{
	avr_spi_t *p = param;
	(void)avr;
	(void)addr;
	spi_access_data(p);
	return p->rx_buffer;
}

static void spi_data_write(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	static const uint8_t half_periods[] = {2, 8, 32, 64};
	avr_spi_t *p = param;
	spi_access_data(p);
	if (p->busy) {
		avr_regbit_set(avr, p->wcol);
		return;
	}
	p->tx_buffer = value;
	avr_core_watch_write(avr, addr, value);
	if (p->mode == SPI_MASTER) {
		const unsigned divisor = avr_regbit_get(avr, p->spr[0])
			| (avr_regbit_get(avr, p->spr[1]) << 1);
		p->half_period = half_periods[divisor] >> avr_regbit_get(avr, p->spr[2]);
		p->busy = 1;
		spi_load_shift_register(p);
		avr_cycle_timer_register(avr, p->half_period, spi_master_clock, p);
	} else if (p->mode == SPI_SLAVE && p->selected) {
		spi_load_shift_register(p);
	}
}

static void spi_control_write(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_spi_t *p = param;
	const uint8_t was_enabled = avr_regbit_get(avr, p->spi.enable);
	avr_core_watch_write(avr, addr, value);
	spi_update_mode(p);
	if (!was_enabled && avr_regbit_get(avr, p->spi.enable) && avr_regbit_get(avr, p->spi.raised))
		avr_raise_interrupt(avr, &p->spi);
}

static void spi_interrupt_started(avr_irq_t *irq, uint32_t value, void *param)
{
	(void)irq;
	avr_spi_t *p = param;
	if (value)
		p->clear_flags &= ~(1 << p->spi.raised.bit);
}

static void spi_byte_input(avr_irq_t *irq, uint32_t value, void *param)
{
	(void)irq;
	avr_spi_t *p = param;
	if (p->mode == SPI_OFF)
		return;
	p->rx_buffer = value;
	avr_raise_interrupt(p->io.avr, &p->spi);
	if (p->mode == SPI_SLAVE)
		avr_raise_irq(p->io.irq + SPI_IRQ_OUTPUT, p->tx_buffer);
}

static void spi_reset(avr_io_t *io)
{
	avr_spi_t *p = (avr_spi_t *)io;
	p->tx_buffer = p->rx_buffer = p->mosi_level = p->clear_flags = 0;
	spi_update_mode(p);
}

static const char * irq_names[SPI_IRQ_COUNT] = {
	[SPI_IRQ_INPUT] = "8<in",
	[SPI_IRQ_OUTPUT] = "8<out",
};

static int spi_ioctl(avr_io_t *io, uint32_t control, void *parameter)
{
	avr_spi_t *p = (avr_spi_t *)io;
	if (control != AVR_IOCTL_SPI_SET_EDGE_OBSERVER(p->name) || !parameter)
		return -1;
	p->edge_observer = *(const avr_spi_edge_observer_t *)parameter;
	return 0;
}

static	avr_io_t	_io = {
	.kind = "spi",
	.reset = spi_reset,
	.ioctl = spi_ioctl,
	.irq_names = irq_names,
};

void avr_spi_init(avr_t * avr, avr_spi_t * p)
{
	p->io = _io;

	avr_register_io(avr, &p->io);
	avr_register_vector(avr, &p->spi);
	// allocate this module's IRQ
	avr_io_setirqs(&p->io, AVR_IOCTL_SPI_GETIRQ(p->name), SPI_IRQ_COUNT, NULL);
	p->ss = avr_ioport_getpin(avr, p->ss_bit);
	p->mosi = avr_ioport_getpin(avr, p->mosi_bit);
	p->miso = avr_ioport_getpin(avr, p->miso_bit);
	p->sck = avr_ioport_getpin(avr, p->sck_bit);
	if (p->ss.port) {
		avr_irq_register_notify(p->ss.port->io.irq + p->ss_bit.bit, spi_ss_changed, p);
		avr_irq_register_notify(p->ss.port->io.irq + IOPORT_IRQ_DIRECTION_ALL, spi_ss_changed, p);
	}
	if (p->sck.port)
		avr_irq_register_notify(p->sck.port->io.irq + p->sck_bit.bit, spi_slave_clock, p);
	avr_irq_register_notify(p->io.irq + SPI_IRQ_INPUT, spi_byte_input, p);
	avr_irq_register_notify(p->spi.irq + AVR_INT_IRQ_RUNNING, spi_interrupt_started, p);

	avr_register_io_write(avr, p->r_spdr, spi_data_write, p);
	avr_register_io_read(avr, p->r_spdr, spi_data_read, p);
	avr_register_io_write(avr, p->r_spsr, spi_status_write, p);
	avr_register_io_read(avr, p->r_spsr, spi_status_read, p);
	avr_register_io_write(avr, p->r_spcr, spi_control_write, p);
	if (p->disabled.reg)
		avr_register_io_write(avr, p->disabled.reg, spi_control_write, p);
}
