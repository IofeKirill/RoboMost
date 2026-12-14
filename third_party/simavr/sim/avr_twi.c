/*
	avr_twi.c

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
#include "avr_twi.h"

/*
 * This block respectfully nicked straight out from the Atmel sample
 * code for AVR315. Typos and all.
 * There is no copyright notice on the original file.
 */
/****************************************************************************
  TWI State codes
****************************************************************************/
// General TWI Master status codes
#define TWI_START                  0x08  // START has been transmitted
#define TWI_REP_START              0x10  // Repeated START has been transmitted
#define TWI_ARB_LOST               0x38  // Arbitration lost

// TWI Master Transmitter status codes
#define TWI_MTX_ADR_ACK            0x18  // SLA+W has been transmitted and ACK received
#define TWI_MTX_ADR_NACK           0x20  // SLA+W has been transmitted and NACK received
#define TWI_MTX_DATA_ACK           0x28  // Data byte has been transmitted and ACK received
#define TWI_MTX_DATA_NACK          0x30  // Data byte has been transmitted and NACK received

// TWI Master Receiver status codes
#define TWI_MRX_ADR_ACK            0x40  // SLA+R has been transmitted and ACK received
#define TWI_MRX_ADR_NACK           0x48  // SLA+R has been transmitted and NACK received
#define TWI_MRX_DATA_ACK           0x50  // Data byte has been received and ACK transmitted
#define TWI_MRX_DATA_NACK          0x58  // Data byte has been received and NACK transmitted

// TWI Slave Transmitter status codes
#define TWI_STX_ADR_ACK            0xA8  // Own SLA+R has been received; ACK has been returned
#define TWI_STX_ADR_ACK_M_ARB_LOST 0xB0  // Arbitration lost in SLA+R/W as Master; own SLA+R has been received; ACK has been returned
#define TWI_STX_DATA_ACK           0xB8  // Data byte in TWDR has been transmitted; ACK has been received
#define TWI_STX_DATA_NACK          0xC0  // Data byte in TWDR has been transmitted; NOT ACK has been received
#define TWI_STX_DATA_ACK_LAST_BYTE 0xC8  // Last data byte in TWDR has been transmitted (TWEA = �0�); ACK has been received

// TWI Slave Receiver status codes
#define TWI_SRX_ADR_ACK            0x60  // Own SLA+W has been received ACK has been returned
#define TWI_SRX_ADR_ACK_M_ARB_LOST 0x68  // Arbitration lost in SLA+R/W as Master; own SLA+W has been received; ACK has been returned
#define TWI_SRX_GEN_ACK            0x70  // General call address has been received; ACK has been returned
#define TWI_SRX_GEN_ACK_M_ARB_LOST 0x78  // Arbitration lost in SLA+R/W as Master; General call address has been received; ACK has been returned
#define TWI_SRX_ADR_DATA_ACK       0x80  // Previously addressed with own SLA+W; data has been received; ACK has been returned
#define TWI_SRX_ADR_DATA_NACK      0x88  // Previously addressed with own SLA+W; data has been received; NOT ACK has been returned
#define TWI_SRX_GEN_DATA_ACK       0x90  // Previously addressed with general call; data has been received; ACK has been returned
#define TWI_SRX_GEN_DATA_NACK      0x98  // Previously addressed with general call; data has been received; NOT ACK has been returned
#define TWI_SRX_STOP_RESTART       0xA0  // A STOP condition or repeated START condition has been received while still addressed as Slave

// TWI Miscellaneous status codes
#define TWI_NO_STATE               0xF8  // No relevant state information available; TWINT = �0�
#define TWI_BUS_ERROR              0x00  // Bus error due to an illegal START or STOP condition

#define AVR_TWI_DEBUG 1

static inline void
_avr_twi_status_set(
		avr_twi_t * p,
		uint8_t v,
		int interrupt)
{
	avr_regbit_setto_raw(p->io.avr, p->twsr, v);
#if AVR_TWI_DEBUG
	AVR_TRACE(p->io.avr, "%s %02x\n", __func__, v);
#endif
	avr_raise_irq(p->io.irq + TWI_IRQ_STATUS, v);
	if (interrupt)
		avr_raise_interrupt(p->io.avr, &p->twi);
}

enum {
	TWI_MASTER_IDLE, TWI_MASTER_START_WAIT, TWI_MASTER_START_LOW,
	TWI_MASTER_STOP_RISE, TWI_MASTER_STOP_RELEASE,
	TWI_MASTER_BIT_RISE, TWI_MASTER_BIT_FALL
};
enum { TWI_MASTER_ADDRESS, TWI_MASTER_WRITE, TWI_MASTER_READ };
enum {
	TWI_SLAVE_IDLE, TWI_SLAVE_ADDRESS, TWI_SLAVE_RECEIVE, TWI_SLAVE_TRANSMIT,
	TWI_SLAVE_HOLD, TWI_SLAVE_IGNORE
};

static void twi_slave_rising(avr_twi_t *p, uint8_t sda);

static void
twi_gpio_level(avr_twi_t *p, uint8_t sda_low, uint8_t scl_low)
{
	p->bus.sda_low = sda_low;
	p->bus.scl_low = scl_low;
	++p->bus.changing;
	avr_ioport_override(p->sda, AVR_IOPORT_OVERRIDE_TWI, p->bus.active, 0,
			sda_low ? AVR_IOPORT_DIRECTION_OUTPUT : AVR_IOPORT_DIRECTION_INPUT);
	avr_ioport_override(p->scl, AVR_IOPORT_OVERRIDE_TWI, p->bus.active, 0,
			scl_low ? AVR_IOPORT_DIRECTION_OUTPUT : AVR_IOPORT_DIRECTION_INPUT);
	--p->bus.changing;
	p->bus.sda_high = avr_ioport_level(p->sda);
	p->bus.scl_high = avr_ioport_level(p->scl);
}

static void
twi_master_level(avr_twi_t *p, avr_cycle_count_t when, uint8_t sda_low,
		uint8_t scl_low, uint8_t force)
{
	twi_gpio_level(p, sda_low, scl_low);
	if (p->observer.notify)
		p->observer.notify(p->observer.context, when, force);
}

static void
twi_gpio_status(avr_twi_t *p, uint8_t status)
{
	p->bus.status = status;
	_avr_twi_status_set(p, status, 1);
}

static uint32_t
twi_half_period(avr_twi_t *p)
{
	avr_t *avr = p->io.avr;
	const uint32_t prescaler = 1u << (2 * avr_regbit_get(avr, p->twps));
	return 8u + avr->data[p->r_twbr] * prescaler;
}

static void
twi_master_put_bit(avr_twi_t *p, avr_cycle_count_t when)
{
	const uint8_t index = p->bus.master.index;
	const uint8_t kind = p->bus.master.kind;
	uint8_t data_low;
	if (kind == TWI_MASTER_READ) {
		data_low = index == 8 ? p->bus.master.ack :
			p->bus.master.peer_answered && !((p->bus.master.peer_data >> (7-index)) & 1);
	} else {
		data_low = index == 8 ? p->bus.master.peer_answered && p->bus.master.ack :
			!((p->bus.master.shift >> (7-index)) & 1);
	}
	twi_master_level(p, when, data_low, 1, 0);
	p->bus.master.phase = TWI_MASTER_BIT_RISE;
}

static uint8_t
twi_master_sample(avr_twi_t *p)
{
	const uint8_t index = p->bus.master.index;
	const uint8_t line = avr_ioport_level(p->sda);
	if (p->bus.master.kind == TWI_MASTER_READ) {
		if (index < 8)
			p->bus.master.shift = (p->bus.master.shift << 1) | line;
		else if (!p->bus.master.ack && !line)
			return 0; /* Another master acknowledges the same byte. */
	} else if (index == 8) {
		p->bus.master.ack = !line;
	} else if ((p->bus.master.shift & (0x80 >> index)) && !line) {
		return 0;
	}
	return 1;
}

static uint8_t
twi_master_byte_status(avr_twi_t *p)
{
	const uint8_t ack = p->bus.master.ack;
	switch (p->bus.master.kind) {
	case TWI_MASTER_ADDRESS:
		if (p->peer_addr & 1)
			return ack ? TWI_MRX_ADR_ACK : TWI_MRX_ADR_NACK;
		return ack ? TWI_MTX_ADR_ACK : TWI_MTX_ADR_NACK;
	case TWI_MASTER_WRITE:
		return ack ? TWI_MTX_DATA_ACK : TWI_MTX_DATA_NACK;
	default:
		p->io.avr->data[p->r_twdr] = p->bus.master.shift;
		return ack ? TWI_MRX_DATA_ACK : TWI_MRX_DATA_NACK;
	}
}

static avr_cycle_count_t
twi_master_clock(avr_t *avr, avr_cycle_count_t when, void *param)
{
	avr_twi_t *p = param;
	const uint32_t half_period = p->bus.master.half_period;
	switch (p->bus.master.phase) {
	case TWI_MASTER_START_WAIT:
		if (!p->bus.master.repeated && p->bus.busy) {
			/* A START request can remain pending while we serve as a slave. */
			if (p->observer.notify)
				p->observer.notify(p->observer.context, when, 1);
			break;
		}
		/* A repeated START releases SDA before raising SCL. */
		twi_master_level(p, when, 0, 0, 1);
		if (p->bus.busy != p->bus.master.repeated ||
				!avr_ioport_level(p->scl) || !avr_ioport_level(p->sda))
			break;
		p->bus.master.owned = p->bus.busy = 1;
		twi_master_level(p, when, 1, 0, 0);
		p->bus.master.phase = TWI_MASTER_START_LOW;
		break;
	case TWI_MASTER_START_LOW:
		twi_master_level(p, when, 1, 1, 0);
		p->bus.master.phase = TWI_MASTER_IDLE;
		twi_gpio_status(p, p->bus.master.repeated ? TWI_REP_START : TWI_START);
		return 0;
	case TWI_MASTER_STOP_RISE:
		twi_master_level(p, when, 1, 0, 1);
		if (avr_ioport_level(p->scl))
			p->bus.master.phase = TWI_MASTER_STOP_RELEASE;
		break;
	case TWI_MASTER_STOP_RELEASE:
		twi_master_level(p, when, 0, 0, 0);
		p->bus.master.phase = TWI_MASTER_IDLE;
		p->bus.master.owned = p->bus.busy = 0;
		avr_regbit_clear(avr, p->twsto);
		p->bus.status = TWI_NO_STATE;
		avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
				avr_twi_irq_msg(TWI_COND_STOP, p->peer_addr, 1));
		return 0;
	case TWI_MASTER_BIT_RISE:
		twi_master_level(p, when, p->bus.sda_low, 0, !p->bus.scl_low);
		if (!avr_ioport_level(p->scl))
			break; /* A peer is stretching SCL. */
		if (!twi_master_sample(p)) {
			p->bus.master.phase = TWI_MASTER_IDLE;
			p->bus.master.owned = 0;
			if (p->bus.master.kind == TWI_MASTER_ADDRESS &&
					avr_regbit_get(avr, p->twea)) {
				/* The winner's address prefix so far agrees with ours.
				 * Listen to the remainder in case they addressed us. */
				const uint8_t index = p->bus.master.index;
				p->bus.slave.phase = TWI_SLAVE_ADDRESS;
				p->bus.slave.index = index;
				p->bus.slave.shift = (uint16_t)p->bus.master.shift >> (8 - index);
				p->bus.slave.arbitration = 1;
				twi_slave_rising(p, 0);
			} else {
				p->bus.slave.phase = TWI_SLAVE_IGNORE;
				twi_gpio_status(p, TWI_ARB_LOST);
			}
			twi_master_level(p, when, 0, 0, 0);
			return 0;
		}
		p->bus.master.phase = TWI_MASTER_BIT_FALL;
		break;
	case TWI_MASTER_BIT_FALL:
		if (++p->bus.master.index == 9) {
			twi_master_level(p, when, 0, 1, 0);
			p->bus.master.phase = TWI_MASTER_IDLE;
			twi_gpio_status(p, twi_master_byte_status(p));
			return 0;
		}
		twi_master_level(p, when, p->bus.sda_low, 1, 0);
		twi_master_put_bit(p, when);
		break;
	default:
		return 0;
	}
	return when + half_period;
}

static void
twi_slave_begin_byte(avr_twi_t *p)
{
	avr_t *avr = p->io.avr;
	const uint8_t status = p->bus.slave.status;
	p->bus.slave.index = p->bus.slave.shift = 0;
	uint8_t sda_low = 0;
	switch (status) {
	case TWI_STX_ADR_ACK:
	case TWI_STX_ADR_ACK_M_ARB_LOST:
	case TWI_STX_DATA_ACK:
		p->bus.slave.phase = TWI_SLAVE_TRANSMIT;
		p->bus.slave.shift = avr->data[p->r_twdr];
		p->bus.slave.ack = avr_regbit_get(avr, p->twea);
		sda_low = !(p->bus.slave.shift & 0x80);
		break;
	case TWI_SRX_ADR_ACK:
	case TWI_SRX_ADR_ACK_M_ARB_LOST:
	case TWI_SRX_GEN_ACK:
	case TWI_SRX_GEN_ACK_M_ARB_LOST:
	case TWI_SRX_ADR_DATA_ACK:
	case TWI_SRX_GEN_DATA_ACK:
		p->bus.slave.phase = TWI_SLAVE_RECEIVE;
		break;
	case TWI_SRX_STOP_RESTART:
		p->bus.slave.phase = p->bus.busy ? TWI_SLAVE_ADDRESS : TWI_SLAVE_IDLE;
		break;
	default:
		p->bus.slave.phase = TWI_SLAVE_IDLE;
		break;
	}
	twi_gpio_level(p, sda_low, 0);
}

static void
twi_slave_hold(avr_twi_t *p, uint8_t status, uint8_t scl_low)
{
	p->bus.slave.status = status;
	p->bus.slave.phase = TWI_SLAVE_HOLD;
	twi_gpio_level(p, 0, scl_low);
	twi_gpio_status(p, status);
}

static void
twi_slave_address(avr_twi_t *p)
{
	avr_t *avr = p->io.avr;
	const uint8_t address = p->bus.slave.shift;
	const uint8_t twar = avr->data[p->r_twar];
	const uint8_t compare = ~avr->data[p->r_twamr] & 0xfe;
	const uint8_t general_call = address == 0;
	const uint8_t matches = general_call ? twar & 1 :
		address > 1 && ((address ^ twar) & compare) == 0;
	const uint8_t arbitration = p->bus.slave.arbitration;
	p->bus.slave.ack = matches && avr_regbit_get(avr, p->twea);
	p->bus.slave.general_call = general_call;
	if (general_call)
		p->bus.slave.status = arbitration ? TWI_SRX_GEN_ACK_M_ARB_LOST : TWI_SRX_GEN_ACK;
	else if (address & 1)
		p->bus.slave.status = arbitration ? TWI_STX_ADR_ACK_M_ARB_LOST : TWI_STX_ADR_ACK;
	else
		p->bus.slave.status = arbitration ? TWI_SRX_ADR_ACK_M_ARB_LOST : TWI_SRX_ADR_ACK;
}

static void
twi_slave_rising(avr_twi_t *p, uint8_t sda)
{
	if (p->bus.slave.index >= 9)
		return;
	const uint8_t index = p->bus.slave.index++;
	const uint8_t phase = p->bus.slave.phase;
	if (phase == TWI_SLAVE_TRANSMIT) {
		if (index == 8)
			p->bus.slave.status = sda ? TWI_STX_DATA_NACK :
					p->bus.slave.ack ? TWI_STX_DATA_ACK : TWI_STX_DATA_ACK_LAST_BYTE;
	} else if (index < 8) {
		p->bus.slave.shift = (p->bus.slave.shift << 1) | sda;
		if (index != 7)
			return;
		if (phase == TWI_SLAVE_ADDRESS) {
			twi_slave_address(p);
		} else {
			p->bus.slave.ack = avr_regbit_get(p->io.avr, p->twea);
			p->bus.slave.status = p->bus.slave.general_call ?
				(p->bus.slave.ack ? TWI_SRX_GEN_DATA_ACK : TWI_SRX_GEN_DATA_NACK) :
				(p->bus.slave.ack ? TWI_SRX_ADR_DATA_ACK : TWI_SRX_ADR_DATA_NACK);
		}
	}
}

static void
twi_slave_falling(avr_twi_t *p)
{
	const uint8_t phase = p->bus.slave.phase;
	const uint8_t index = p->bus.slave.index;
	if (index == 9) {
		if (phase == TWI_SLAVE_ADDRESS && !p->bus.slave.ack) {
			p->bus.slave.phase = TWI_SLAVE_IGNORE;
			if (p->bus.slave.arbitration)
				twi_gpio_status(p, TWI_ARB_LOST);
			return;
		}
		if (phase == TWI_SLAVE_RECEIVE)
			p->io.avr->data[p->r_twdr] = p->bus.slave.shift;
		twi_slave_hold(p, p->bus.slave.status, 1);
		return;
	}
	const uint8_t sda_low = phase == TWI_SLAVE_TRANSMIT ?
		(index < 8 && !(p->bus.slave.shift & (0x80 >> index))) :
		(index == 8 && p->bus.slave.ack);
	twi_gpio_level(p, sda_low, 0);
}

static void
twi_gpio_input(struct avr_irq_t *irq, uint32_t value, void *param)
{
	avr_twi_t *p = param;
	(void)irq;
	(void)value;
	if (!p->bus.active || p->bus.changing)
		return;
	const uint8_t previous_sda = p->bus.sda_high;
	const uint8_t previous_scl = p->bus.scl_high;
	const uint8_t sda = p->bus.sda_high = avr_ioport_level(p->sda);
	const uint8_t scl = p->bus.scl_high = avr_ioport_level(p->scl);
	const uint8_t phase = p->bus.slave.phase;
	if (p->bus.master.owned) {
		if (p->bus.master.phase != TWI_MASTER_BIT_FALL)
			return;
		if (!scl && previous_scl) {
			/* When another master cuts SCL high short, synchronize to it. */
			avr_cycle_timer_register(p->io.avr, 1, twi_master_clock, p);
		} else if (scl && previous_scl && sda != previous_sda) {
			avr_cycle_timer_cancel(p->io.avr, twi_master_clock, p);
			p->bus.master.phase = TWI_MASTER_IDLE;
			p->bus.master.owned = 0;
			p->bus.busy = !sda;
			twi_gpio_level(p, 0, 0);
			twi_gpio_status(p, TWI_BUS_ERROR);
		}
		return;
	}
	if (scl && previous_scl && sda != previous_sda) {
		p->bus.busy = !sda;
		if ((phase == TWI_SLAVE_ADDRESS || phase == TWI_SLAVE_RECEIVE ||
				phase == TWI_SLAVE_TRANSMIT) && p->bus.slave.index > 1) {
			twi_slave_hold(p, TWI_BUS_ERROR, 0);
		} else if (phase == TWI_SLAVE_RECEIVE || phase == TWI_SLAVE_TRANSMIT) {
			twi_slave_hold(p, TWI_SRX_STOP_RESTART, !sda);
		} else if (phase != TWI_SLAVE_HOLD) {
			p->bus.slave.phase = sda ? TWI_SLAVE_IDLE : TWI_SLAVE_ADDRESS;
			p->bus.slave.index = p->bus.slave.shift = 0;
			p->bus.slave.arbitration = 0;
		}
	} else if (scl != previous_scl && (phase == TWI_SLAVE_ADDRESS ||
			phase == TWI_SLAVE_RECEIVE || phase == TWI_SLAVE_TRANSMIT)) {
		if (scl)
			twi_slave_rising(p, sda);
		else
			twi_slave_falling(p);
	}
}

static void
twi_gpio_set_active(avr_twi_t *p, uint8_t enabled)
{
	avr_t *avr = p->io.avr;
	if (enabled == p->bus.active)
		return;
	avr_cycle_timer_cancel(avr, twi_master_clock, p);
	memset(&p->bus, 0, sizeof(p->bus));
	p->bus.active = enabled;
	p->bus.status = TWI_NO_STATE;
	twi_gpio_level(p, 0, 0);
	if (!enabled) {
		avr_clear_interrupt(avr, &p->twi);
		avr_regbit_clear(avr, p->twi.raised);
		avr_regbit_clear(avr, p->twsta);
		avr_regbit_clear(avr, p->twsto);
		_avr_twi_status_set(p, TWI_NO_STATE, 0);
	}
}

void
avr_twi_clock_gate(avr_twi_t *p)
{
	avr_t *avr = p->io.avr;
	if (p->sda.port)
		twi_gpio_set_active(p, avr_regbit_get(avr, p->twen) &&
				!avr_regbit_get(avr, p->disabled));
}

static void
twi_gpio_write(avr_twi_t *p, uint8_t value)
{
	avr_t *avr = p->io.avr;
	const uint8_t flag = avr_regbit_get(avr, p->twi.raised);
	const uint8_t ack_write = (value >> p->twi.raised.bit) & 1;
	const uint8_t was_enabled = p->bus.active;
	const uint8_t retained = (flag << p->twi.raised.bit) |
			(avr_regbit_get(avr, p->twwc) << p->twwc.bit);
	/* TWINT is W1C. TWWC and the reserved bit are not firmware-writable. */
	avr_core_watch_write(avr, p->r_twcr, (value & 0x75) | retained);
	avr_twi_clock_gate(p);
	if (!p->bus.active)
		return;
	if (!ack_write) {
		if (flag && !avr_regbit_get(avr, p->disabled) &&
				avr_regbit_get(avr, p->twi.enable))
			avr_raise_interrupt(avr, &p->twi);
		return;
	}
	const uint8_t waiting_start = p->bus.master.phase == TWI_MASTER_START_WAIT &&
			!p->bus.master.owned;
	if (p->bus.master.phase != TWI_MASTER_IDLE && !waiting_start)
		return;
	const uint8_t status = p->bus.status;
	avr_clear_interrupt(avr, &p->twi);
	avr_regbit_clear(avr, p->twi.raised);
	_avr_twi_status_set(p, TWI_NO_STATE, 0);
	p->bus.master.half_period = twi_half_period(p);
	const uint32_t half_period = p->bus.master.half_period;
	if (avr_regbit_get(avr, p->twsto)) {
		if (p->bus.master.owned) {
			twi_master_level(p, avr->cycle, 1, 1, 0);
			p->bus.master.phase = TWI_MASTER_STOP_RISE;
			avr_cycle_timer_register(avr, half_period, twi_master_clock, p);
		} else {
			avr_regbit_clear(avr, p->twsto);
			avr_cycle_timer_cancel(avr, twi_master_clock, p);
			p->bus.master.phase = TWI_MASTER_IDLE;
			p->bus.slave.phase = TWI_SLAVE_IDLE;
			twi_gpio_level(p, 0, 0);
		}
		return;
	}
	if (avr_regbit_get(avr, p->twsta)) {
		p->bus.master.repeated = p->bus.master.owned;
		if (p->bus.master.repeated)
			twi_master_level(p, avr->cycle, 0, 1, 0);
		else if (p->bus.slave.phase == TWI_SLAVE_HOLD)
			twi_slave_begin_byte(p);
		p->bus.master.phase = TWI_MASTER_START_WAIT;
		avr_cycle_timer_register(avr, half_period, twi_master_clock, p);
		return;
	}
	if (waiting_start) {
		avr_cycle_timer_cancel(avr, twi_master_clock, p);
		p->bus.master.phase = TWI_MASTER_IDLE;
	}
	if (p->bus.master.owned && flag) {
		uint8_t message;
		const uint8_t data = avr->data[p->r_twdr];
		p->bus.master.index = p->bus.master.peer_answered = 0;
		p->bus.master.shift = data;
		p->bus.master.ack = 0;
		if (status == TWI_START || status == TWI_REP_START) {
			p->bus.master.kind = TWI_MASTER_ADDRESS;
			p->peer_addr = data;
			message = TWI_COND_START;
		} else if (p->peer_addr & 1) {
			p->bus.master.kind = TWI_MASTER_READ;
			p->bus.master.shift = 0;
			p->bus.master.ack = avr_regbit_get(avr, p->twea);
			message = TWI_COND_READ | (p->bus.master.ack ? TWI_COND_ACK : 0);
		} else {
			p->bus.master.kind = TWI_MASTER_WRITE;
			message = TWI_COND_WRITE;
		}
		avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
				avr_twi_irq_msg(message, p->peer_addr, data));
		twi_master_put_bit(p, avr->cycle);
		avr_cycle_timer_register(avr, half_period, twi_master_clock, p);
	} else if (p->bus.slave.phase == TWI_SLAVE_HOLD && was_enabled) {
		twi_slave_begin_byte(p);
	}
}

static void
twi_gpio_irq_return(struct avr_irq_t *irq, uint32_t running, void *param)
{
	avr_twi_t *p = param;
	(void)irq;
	if (!running && p->bus.active && avr_regbit_get(p->io.avr, p->twi.raised))
		avr_raise_interrupt(p->io.avr, &p->twi);
}

static int
twi_ioctl(avr_io_t *io, uint32_t ctl, void *param)
{
	avr_twi_t *p = (avr_twi_t *)io;
	if (ctl != AVR_IOCTL_TWI_SET_EDGE_OBSERVER(p->name) || !param || !p->sda.port)
		return -1;
	p->observer = *(const avr_twi_edge_observer_t *)param;
	return 0;
}

static avr_cycle_count_t
avr_twi_set_state_timer(
		struct avr_t * avr,
		avr_cycle_count_t when,
		void * param)
{
	avr_twi_t * p = (avr_twi_t *)param;
	_avr_twi_status_set(p, p->next_twstate, 1);
	p->next_twstate = 0;
	return 0;
}

// Quick exponent helper for integer values > 0.
static uint32_t _avr_twi_quick_exp(uint8_t base, uint8_t exp)
{
	uint32_t result = 1;
	for (uint8_t i=exp; i>0; i--)
		result *= base;
	return result;
}

/*
 * This is supposed to trigger a timer whose duration is a multiple
 * of 'twi' clock cycles, which should be derived from the prescaler
 * (100khz, 400khz etc).
 * Right now it cheats and uses one twi cycle == one usec.
 */

static void
_avr_twi_delay_state(
		avr_twi_t * p,
		int twi_cycles,
		uint8_t state)
{
	p->next_twstate = state;
	uint8_t prescale = avr_regbit_get(p->io.avr, p->twps);
	uint16_t bitrate =  p->io.avr->data[p->r_twbr];
	uint32_t clockdiv = 16u+((bitrate<<1u)*_avr_twi_quick_exp(4,prescale));
	//One TWI cycle is "clockdiv" AVR Cycles. So we can wait in these directly.
	// printf("Waiting %d cycles\n",clockdiv*twi_cycles);
	avr_cycle_timer_register(
			p->io.avr, twi_cycles*clockdiv, avr_twi_set_state_timer, p);
}

static void
avr_twi_write(
		struct avr_t * avr,
		avr_io_addr_t addr,
		uint8_t v,
		void * param)
{
	avr_twi_t * p = (avr_twi_t *)param;

	if (p->sda.port) {
		twi_gpio_write(p, v);
		return;
	}

	uint8_t twen = avr_regbit_get(avr, p->twen);
	uint8_t twsta = avr_regbit_get(avr, p->twsta);
	uint8_t twsto = avr_regbit_get(avr, p->twsto);
	uint8_t twint = avr_regbit_get(avr, p->twi.raised);

	avr_core_watch_write(avr, addr, v);
#if AVR_TWI_DEBUG
	AVR_TRACE(avr, "%s %02x START:%d STOP:%d ACK:%d INT:%d TWSR:%02x (state %02x)\n",
			__func__, v,
			avr_regbit_get(avr, p->twsta),
			avr_regbit_get(avr, p->twsto),
			avr_regbit_get(avr, p->twea),
			avr_regbit_get(avr, p->twi.raised),
			avr_regbit_get_raw(p->io.avr, p->twsr), p->state);
#endif
	if (twen != avr_regbit_get(avr, p->twen)) {
		twen = !twen;
		if (!twen) { // if we were running, now now are not
			avr_regbit_clear(avr, p->twea);
			avr_regbit_clear(avr, p->twsta);
			avr_regbit_clear(avr, p->twsto);
			avr_clear_interrupt(avr, &p->twi);
			avr_core_watch_write(avr, p->r_twdr, 0xff);
			_avr_twi_status_set(p, TWI_NO_STATE, 0);
			p->state = 0;
			p->peer_addr = 0;
		}
		AVR_TRACE(avr, "TWEN: %d\n", twen);
		if (avr->data[p->r_twar]) {
			AVR_TRACE(avr, "TWEN Slave: %02x&%02x\n", avr->data[p->r_twar] >> 1, avr->data[p->r_twamr] >> 1);
			p->state |= TWI_COND_SLAVE;
		}
	}
	if (!twen)
		return;

	uint8_t cleared = avr_regbit_get(avr, p->twi.raised);

	/*int cleared = */
	avr_clear_interrupt_if(avr, &p->twi, twint);
//	AVR_TRACE(avr, "cleared %d\n", cleared);

	if (!twsto && avr_regbit_get(avr, p->twsto)) {
		// generate a stop condition
#if AVR_TWI_DEBUG
		AVR_TRACE(avr, "<<<<< I2C stop\n");
#endif
		if (p->state) { // doing stuff
			if (p->state & TWI_COND_START) {
				avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
						avr_twi_irq_msg(TWI_COND_STOP, p->peer_addr, 1));
			}
		}
		/* clear stop condition regardless of status */
		avr_regbit_clear(avr, p->twsto);
		_avr_twi_status_set(p, TWI_NO_STATE, 0);
		p->state = 0;
	}
	if (!twsta && avr_regbit_get(avr, p->twsta)) {
#if AVR_TWI_DEBUG
		AVR_TRACE(avr, ">>>>> I2C %sstart\n", p->state & TWI_COND_START ? "RE" : "");
#endif
		// generate a start condition
		if (p->state & TWI_COND_START)
			_avr_twi_delay_state(p, 0, TWI_REP_START);
		else
			_avr_twi_delay_state(p, 0, TWI_START);
		p->peer_addr = 0;
		p->state = TWI_COND_START;
	}

	int data = cleared &&
			!avr_regbit_get(avr, p->twsta) &&
			!avr_regbit_get(avr, p->twsto);

	if (!data)
		return;

	int do_read = p->peer_addr & 1;
	int do_ack = avr_regbit_get(avr, p->twea) != 0;

	if (p->state & TWI_COND_SLAVE) {
		// writing or reading a byte
		if (p->state & TWI_COND_ADDR) {
#if AVR_TWI_DEBUG
			if (do_read)
				AVR_TRACE(avr, "I2C slave READ byte\n");
			else
				AVR_TRACE(avr, "I2C slave WRITE byte\n");
#endif
			if (do_read) {
				if (p->state & TWI_COND_WRITE)	{
					avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
						avr_twi_irq_msg(TWI_COND_READ | TWI_COND_ACK, p->peer_addr, avr->data[p->r_twdr]));
				}
#if AVR_TWI_DEBUG
				else
					AVR_TRACE(avr, "I2C latch is not ready, do nothing\n");
#endif
			} else {
				avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
					avr_twi_irq_msg(TWI_COND_ACK, p->peer_addr, 0));
			}
			avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
					avr_twi_irq_msg(TWI_COND_ADDR + (do_ack ? TWI_COND_ACK : 0), p->peer_addr, avr->data[p->r_twdr]));
		} else {	// address, acknowledge it
			p->state |= TWI_COND_ADDR;
			avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
					avr_twi_irq_msg(
						TWI_COND_ADDR |
							(do_ack ? TWI_COND_ACK : 0) |
							(p->state & TWI_COND_WRITE ? TWI_COND_READ : 0),
						p->peer_addr, avr->data[p->r_twdr]));
		}
	} else {

		// writing or reading a byte
		if (p->state & TWI_COND_ADDR) {
#if AVR_TWI_DEBUG
			if (do_read)
				AVR_TRACE(avr, "I2C READ byte from %02x\n", p->peer_addr);
			else
				AVR_TRACE(avr, "I2C WRITE byte %02x to %02x\n", avr->data[p->r_twdr], p->peer_addr);
#endif
			// a normal data byte
			uint8_t msgv = do_read ? TWI_COND_READ : TWI_COND_WRITE;

			if (do_ack)
				msgv |= TWI_COND_ACK;

			p->state &= ~TWI_COND_ACK;	// clear ACK bit

			AVR_TRACE(avr, "state %02x want %02x\n", p->state, msgv);
			// if the latch is ready... as set by writing/reading the TWDR
			if (p->state & msgv) {

				// we send an IRQ and we /expect/ a slave to reply
				// immediately via an IRQ to set the COND_ACK bit
				// otherwise it's assumed it's been nacked...
				avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
						avr_twi_irq_msg(msgv, p->peer_addr, avr->data[p->r_twdr]));

				if (do_read) { // read ?
					_avr_twi_delay_state(p, 9,
							msgv & TWI_COND_ACK ?
									TWI_MRX_DATA_ACK : TWI_MRX_DATA_NACK);
				} else {
					_avr_twi_delay_state(p, 9,
							p->state & TWI_COND_ACK ?
									TWI_MTX_DATA_ACK : TWI_MTX_DATA_NACK);
				}
			}
#if AVR_TWI_DEBUG
			else
				AVR_TRACE(avr, "I2C latch is not ready, do nothing\n");
#endif
		} else if (p->state) {
#if AVR_TWI_DEBUG
			AVR_TRACE(avr, "I2C Master address %02x\n", avr->data[p->r_twdr]);
#endif
			// send the address
			p->state |= TWI_COND_ADDR;
			p->peer_addr = avr->data[p->r_twdr];
			p->state &= ~TWI_COND_ACK;	// clear ACK bit

			// we send an IRQ and we /expect/ a slave to reply
			// immediately via an IRQ tp set the COND_ACK bit
			// otherwise it's assumed it's been nacked...
			avr_raise_irq(p->io.irq + TWI_IRQ_OUTPUT,
					avr_twi_irq_msg(TWI_COND_START, p->peer_addr, 0));

			if (p->peer_addr & 1) { // read ?
				p->state |= TWI_COND_READ;	// always allow read to start with
				_avr_twi_delay_state(p, 9,
						p->state & TWI_COND_ACK ?
								TWI_MRX_ADR_ACK : TWI_MRX_ADR_NACK);
			} else {
				if(p->state & TWI_COND_ADDR){
					_avr_twi_delay_state(p, 0,
							p->state & TWI_COND_ACK ?
									TWI_MTX_ADR_ACK : TWI_MTX_ADR_NACK);
				}else{
					_avr_twi_delay_state(p, 9,
							p->state & TWI_COND_ACK ?
									TWI_MTX_DATA_ACK : TWI_MTX_DATA_NACK);
				}
			}
		}
		p->state &= ~TWI_COND_WRITE;
	}
}

/*
 * Write data to the latch, tell the system we have something
 * to send next
 */
static void
avr_twi_write_data(
		struct avr_t * avr,
		avr_io_addr_t addr,
		uint8_t v,
		void * param)
{
	avr_twi_t * p = (avr_twi_t *)param;

	if (p->sda.port) {
		if (avr_regbit_get(avr, p->twi.raised)) {
			avr_core_watch_write(avr, addr, v);
			avr_regbit_clear(avr, p->twwc);
		} else {
			avr_regbit_set(avr, p->twwc);
		}
		return;
	}

	avr_core_watch_write(avr, addr, v);
	// tell system we have something in the write latch
	p->state |= TWI_COND_WRITE;
}

/*
 * Read data from the latch, tell the system can receive a new byte
 */
static uint8_t
avr_twi_read_data(
		struct avr_t * avr,
		avr_io_addr_t addr,
		void * param)
{
	avr_twi_t * p = (avr_twi_t *)param;

	if (p->sda.port)
		return avr_core_watch_read(avr, addr);

	// tell system we can receive another byte
	p->state |= TWI_COND_READ;
	return avr->data[p->r_twdr];
}

/*
 * prevent code from rewriting out status bits, since we actually use them!
 */
static void
avr_twi_write_status(
		struct avr_t * avr,
		avr_io_addr_t addr,
		uint8_t v,
		void * param)
{
	avr_twi_t * p = (avr_twi_t *)param;
	if (p->sda.port) {
		avr_core_watch_write(avr, addr, (avr->data[addr] & 0xf8) | (v & 3));
		return;
	}
	uint8_t sr = avr_regbit_get(avr, p->twsr);
	uint8_t c = avr_regbit_get(avr, p->twps);

	avr_core_watch_write(avr, addr, v);
	avr_regbit_setto(avr, p->twsr, sr);	// force restore

	if (c != avr_regbit_get(avr, p->twps)) {
		// prescaler bits changed...
	}
}

static void
twi_gpio_write_address_mask(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	(void)param;
	avr_core_watch_write(avr, addr, value & 0xfe);
}

static void
avr_twi_irq_input(
		struct avr_irq_t * irq,
		uint32_t value,
		void * param)
{
	avr_twi_t * p = (avr_twi_t *)param;
	avr_t * avr = p->io.avr;

	// check to see if we are enabled
	if (!avr_regbit_get(avr, p->twen))
		return;
	avr_twi_msg_irq_t msg;
	msg.u.v = value;
	if (p->sda.port) {
		if (msg.u.twi.msg & TWI_COND_ACK) {
			p->bus.master.peer_answered = 1;
			p->bus.master.ack = msg.u.twi.data & 1;
		}
		if (msg.u.twi.msg & TWI_COND_READ) {
			p->bus.master.peer_answered = 1;
			p->bus.master.peer_data = msg.u.twi.data;
		}
		return;
	}

	AVR_TRACE(avr, "%s %08x\n", __func__, value);

	// receiving an attempt at waking a slave
	if (msg.u.twi.msg & TWI_COND_START) {
		p->state = 0;
		p->peer_addr = 0;
		if (msg.u.twi.msg & TWI_COND_ADDR) {
			uint8_t mask = ~avr->data[p->r_twamr] >> 1;
			AVR_TRACE(avr, "I2C slave start %2x (want %02x&%02x)\n",
				msg.u.twi.addr, avr->data[p->r_twar] >> 1, mask);
			p->peer_addr = msg.u.twi.addr & mask;
			if (p->peer_addr == ((avr->data[p->r_twar] >> 1) & mask)) {
				// address match, we're talking
				p->state = TWI_COND_SLAVE;
				// INVERSE logic here
				if (!(msg.u.twi.msg & TWI_COND_WRITE))
					p->peer_addr |= 1;
				_avr_twi_delay_state(p, 9,
					msg.u.twi.msg & TWI_COND_WRITE ?
						TWI_SRX_ADR_ACK : TWI_STX_ADR_ACK );
			}
		} else {
			// "general call" address
			AVR_TRACE(avr, "I2C slave start without address?\n");
			if (avr->data[p->r_twar] & 1) {
				// TODO
			}
		}
	}
	if (msg.u.twi.msg & TWI_COND_STOP) {
		_avr_twi_delay_state(p, 9,
			msg.u.twi.msg & TWI_COND_WRITE ?
				TWI_SRX_ADR_ACK : TWI_STX_ADR_ACK );
	}
	// receiving an acknowledge bit
	if (msg.u.twi.msg & TWI_COND_ACK) {
#if AVR_TWI_DEBUG
		AVR_TRACE(avr, "I2C received ACK:%d\n", msg.u.twi.data & 1);
#endif
		if (msg.u.twi.data & 1)
			p->state |= TWI_COND_ACK;
		else
			p->state &= ~TWI_COND_ACK;
	}
	if (p->state & TWI_COND_SLAVE) {
		if (msg.u.twi.msg & TWI_COND_WRITE) {
			avr->data[p->r_twdr] = msg.u.twi.data;
			_avr_twi_delay_state(p, 9, TWI_SRX_ADR_DATA_ACK );
		}
	} else {
		// receive a data byte from a slave
		if (msg.u.twi.msg & TWI_COND_READ) {
#if AVR_TWI_DEBUG
			AVR_TRACE(avr, "I2C received %02x\n", msg.u.twi.data);
#endif
			avr->data[p->r_twdr] = msg.u.twi.data;
		}
	}
}

void avr_twi_reset(struct avr_io_t *io)
{
	avr_twi_t * p = (avr_twi_t *)io;
	avr_irq_register_notify(p->io.irq + TWI_IRQ_INPUT, avr_twi_irq_input, p);
	p->state = p->peer_addr = 0;
	memset(&p->bus, 0, sizeof(p->bus));
	p->bus.status = TWI_NO_STATE;
	if (p->sda.port) {
		avr_cycle_timer_cancel(p->io.avr, twi_master_clock, p);
		avr_irq_register_notify(p->twi.irq + AVR_INT_IRQ_RUNNING, twi_gpio_irq_return, p);
		p->io.avr->data[p->r_twar] = 0xfe;
	}
	avr_regbit_setto_raw(p->io.avr, p->twsr, TWI_NO_STATE);
	p->io.avr->data[p->r_twdr] = 0xff;
}

static const char * irq_names[TWI_IRQ_COUNT] = {
	[TWI_IRQ_INPUT] = "8<input",
	[TWI_IRQ_OUTPUT] = "32>output",
	[TWI_IRQ_STATUS] = "8>status",
};

static	avr_io_t	_io = {
	.kind = "twi",
	.reset = avr_twi_reset,
	.ioctl = twi_ioctl,
	.irq_names = irq_names,
};

void avr_twi_init(avr_t * avr, avr_twi_t * p)
{
	p->io = _io;
	avr_register_io(avr, &p->io);
	avr_register_vector(avr, &p->twi);
	p->sda = avr_ioport_getpin(avr, p->sda_bit);
	p->scl = avr_ioport_getpin(avr, p->scl_bit);
	if (p->sda.port && p->scl.port) {
		avr_irq_register_notify(p->sda.port->io.irq + p->sda_bit.bit, twi_gpio_input, p);
		avr_irq_register_notify(p->scl.port->io.irq + p->scl_bit.bit, twi_gpio_input, p);
	}

	//printf("%s TWI%c init\n", __FUNCTION__, p->name);

	// allocate this module's IRQ
	avr_io_setirqs(&p->io, AVR_IOCTL_TWI_GETIRQ(p->name), TWI_IRQ_COUNT, NULL);

	avr_register_io_write(avr, p->twen.reg, avr_twi_write, p);
	avr_register_io_write(avr, p->r_twdr, avr_twi_write_data, p);
	avr_register_io_read(avr, p->r_twdr, avr_twi_read_data, p);
	avr_register_io_write(avr, p->twsr.reg, avr_twi_write_status, p);
	if (p->sda.port)
		avr_register_io_write(avr, p->r_twamr, twi_gpio_write_address_mask, p);
}

uint32_t
avr_twi_irq_msg(
		uint8_t msg,
		uint8_t addr,
		uint8_t data)
{
	avr_twi_msg_irq_t _msg = {
			.u.twi.msg = msg,
			.u.twi.addr = addr,
			.u.twi.data = data,
	};
	return _msg.u.v;
}
