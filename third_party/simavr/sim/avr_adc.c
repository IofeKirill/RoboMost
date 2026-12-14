/*
	avr_adc.c

	Copyright 2008, 2010 Michel Pollet <buserror@gmail.com>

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
#include "sim_time.h"
#include "avr_adc.h"

static void avr_adc_start_conversion(avr_adc_t *p, avr_cycle_count_t start, int triggered);

static avr_cycle_count_t
avr_adc_int_raise(
		struct avr_t * avr, avr_cycle_count_t when, void * param)
{
	avr_adc_t * p = (avr_adc_t *)param;
	p->converting = 0;
	if (avr_regbit_get(avr, p->aden)) {
                if (!p->read_status) {
                    /* Update I/O registers. */

                    avr->data[p->r_adcl] = p->result & 0xff;
                    avr->data[p->r_adch] = p->result >> 8;
                }
		if (p->adts_mode == avr_adts_free_running)
			avr_adc_start_conversion(p, when, 0);
		else
			avr_regbit_clear(avr, p->adsc);
		avr_raise_interrupt(avr, &p->adc);
	}
	return 0;
}

static avr_cycle_count_t
avr_adc_convert(struct avr_t * avr, avr_cycle_count_t when, void * param)
{
        avr_adc_t *p = (avr_adc_t *)param;

        p->first = 0; // Converter initialised

        /* Ask the calling program for inputs. */

	avr_adc_mux_t mux = p->muxmode[p->current_muxi];
        union {
                avr_adc_mux_t mux;
                uint32_t v;
        } e = { .mux = mux };
        avr_raise_irq(p->io.irq + ADC_IRQ_OUT_TRIGGER, e.v);

	// optional shift left/right
	uint8_t shift = p->current_extras.adjust ? 6 : 0; // shift LEFT

	int32_t reg = 0, clipped = 0;
	switch (mux.kind) {
		case ADC_MUX_SINGLE:
			reg = p->adc_values[mux.src];
			break;
		case ADC_MUX_DIFF:
			if (mux.gain == 0)
				mux.gain = 1;
			reg = ((uint32_t)p->adc_values[mux.src] * mux.gain) -
					((uint32_t)p->adc_values[mux.diff] * mux.gain);
			break;
		case ADC_MUX_TEMP:
			reg = p->temp; // assumed to be already calibrated somehow
			break;
		case ADC_MUX_REF:
			reg = mux.src; // reference voltage
			break;
		case ADC_MUX_VCC4:
			if ( !avr->vcc) {
				AVR_LOG(avr, LOG_WARNING, "ADC: missing VCC analog voltage\n");
			} else
				reg = avr->vcc / 4;
			break;
	}

	int32_t vref = 3300;
	uint16_t ref = p->ref_values[p->current_refi];

	switch (ref) {
		case ADC_VREF_VCC:
			if (!avr->vcc)
				AVR_LOG(avr, LOG_WARNING, "ADC: missing VCC analog voltage\n");
			else
				vref = avr->vcc;
			break;
		case ADC_VREF_AREF:
			if (!avr->aref)
				AVR_LOG(avr, LOG_WARNING, "ADC: missing AREF analog voltage\n");
			else
				vref = avr->aref;
			break;
		case ADC_VREF_AVCC:
			if (!avr->avcc)
				AVR_LOG(avr, LOG_WARNING, "ADC: missing AVCC analog voltage\n");
			else
				vref = avr->avcc;
			break;
		default:
			vref = ref;
	}
//	printf("ADCL %d:%3d:%3d read %4d vref %d:%d=%d\n",
//			mux.kind, mux.diff, mux.src,
//			reg, refi, ref, vref);

        if (mux.kind == ADC_MUX_DIFF) {
                if (p->current_extras.negate)
                        reg = -reg;
                if (p->current_extras.bipolar) {
                        reg = (reg * (int32_t)0x1ff) / vref; // scale to 9 bits
                        if (reg > (int32_t)0x1ff) {
                                clipped = 0x1ff;
                        } else if (reg < -(int32_t)0x1ff) {
                                clipped = 0x200;
                        }
                } else {
                        reg = (reg * (int32_t)0x3ff) / vref; // scale to 10 bit
                        if (reg < 0 || reg > (int32_t)0x3ff)
                                clipped = 0x1ff;
                }
        } else {
            reg = (reg * (p->quantize_10bit ? (int32_t)1024 : (int32_t)1023)) / vref;
            if (reg < 0 || reg > (int32_t)0x3ff)
                clipped = 0x3ff;
        }
//	printf("ADC to 9/10 bits 0x%x %d\n", reg, reg);
	if (clipped) {
		AVR_LOG(avr, LOG_WARNING,
                        "ADC: channel %d clipped %u/%u VREF %d\n",
                        p->current_muxi, reg, clipped, vref);
		reg = clipped;
	}
        reg &= 0x3ff;
	reg <<= shift;
//	printf("ADC to 9/10 bits %x shifted %d\n", reg, shift);
        p->result = reg;

        /* Complete the conversion 11.5 ADC clocks after sampling. */

	const avr_cycle_count_t deadline = when + 23 * p->current_prescale / 2;
	avr_cycle_timer_register(avr, deadline > avr->cycle ? deadline - avr->cycle : 0,
			avr_adc_int_raise, p);
        return 0;
}

/*
 * From Datasheet:
 * "When ADCL is read, the ADC Data Register is not updated until ADCH is read.
 * Consequently, if the result is left adjusted and no more than 8-bit
 * precision is required, it is sufficient to read ADCH.
 * Otherwise, ADCL must be read first, then ADCH."
 */

static uint8_t
avr_adc_read_l(
		struct avr_t * avr, avr_io_addr_t addr, void * param)
{
	avr_adc_t * p = (avr_adc_t *)param;

	p->read_status = 1; // Set the update interlock.
	return avr_core_watch_read(avr, addr);
}

static uint8_t
avr_adc_read_h(
		struct avr_t * avr, avr_io_addr_t addr, void * param)
{
	avr_adc_t * p = (avr_adc_t *)param;

        p->read_status = 0; // Clear the update interlock.
        return avr_core_watch_read(avr, addr);
}

static void avr_adc_start_conversion(avr_adc_t *p, avr_cycle_count_t start, int triggered)
{
	avr_t *avr = p->io.avr;
	if (p->clock_gated || p->converting || !avr_regbit_get(avr, p->aden))
		return;

	p->converting = 1;
	avr_regbit_set(avr, p->adsc);
	p->current_muxi = avr_regbit_get_array(avr, p->mux, ARRAY_SIZE(p->mux));
	p->current_refi = avr_regbit_get_array(avr, p->ref, ARRAY_SIZE(p->ref));
	const uint8_t divider = avr_regbit_get_array(avr, p->adps, ARRAY_SIZE(p->adps));
	p->current_prescale = 1 << (divider ? divider : 1);
	p->current_extras.bipolar = p->bin.reg && avr_regbit_get(avr, p->bin);
	p->current_extras.negate = p->ipr.reg && avr_regbit_get(avr, p->ipr);
	p->current_extras.adjust = avr_regbit_get(avr, p->adlar);

	// Hardware auto-trigger starts at a defined prescaler phase. The ADC
	// samples after two ADC clocks and three clkCPU synchronization clocks.
	if (triggered) {
		start += 3;
		p->prescale_start = start;
	}
	const avr_cycle_count_t sample = start
		+ p->current_prescale * (p->first ? 27 : triggered ? 4 : 3) / 2;
	avr_cycle_timer_register(avr, sample > avr->cycle ? sample - avr->cycle : 0,
			avr_adc_convert, p);
}

static void avr_adc_start_manual(avr_adc_t *p)
{
	avr_t *avr = p->io.avr;
	if (p->converting || !avr_regbit_get(avr, p->aden))
		return;
	const uint8_t select = avr_regbit_get_array(avr, p->adps, ARRAY_SIZE(p->adps));
	const unsigned divider = 1u << (select ? select : 1);
	/* ADSC is synchronized to the next rising edge of the running ADC clock. */
	const avr_cycle_count_t phase = (avr->cycle - p->prescale_start) % divider;
	avr_adc_start_conversion(p, avr->cycle + divider - phase, 0);
}

static void avr_adc_select_trigger(avr_adc_t *p)
{
	avr_t *avr = p->io.avr;
	const uint8_t select = avr_regbit_get_array(avr, p->adts, ARRAY_SIZE(p->adts));
	avr_int_vector_t *source = p->trigger_sources[select];
	const int enabled = avr_regbit_get(avr, p->adate);
	const int high = source && avr_regbit_get(avr, source->raised);
	const int source_edge = source != p->trigger_source && !p->trigger_high && high;
	p->trigger_source = source;
	p->trigger_high = high;
	p->adts_mode = enabled ? p->adts_op[select] : avr_adts_none;
	if (enabled && source_edge)
		avr_adc_start_conversion(p, avr->cycle, 1);
}

static void avr_adc_trigger_notify(avr_irq_t *irq, uint32_t value, void *param)
{
	avr_adc_t *p = param;
	if (!p->trigger_source || irq != p->trigger_source->irq + AVR_INT_IRQ_PENDING)
		return;
	const int rising = !p->trigger_high && value;
	p->trigger_high = !!value;
	if (rising && avr_regbit_get(p->io.avr, p->adate))
		avr_adc_start_conversion(p, p->io.avr->cycle, 1);
}

void avr_adc_connect_trigger(avr_adc_t *p, uint8_t select, avr_int_vector_t *vector)
{
	if (select == 0 || select >= ARRAY_SIZE(p->trigger_sources) || !vector->raised.reg)
		return;
	p->trigger_sources[select] = vector;
	avr_irq_register_notify(vector->irq + AVR_INT_IRQ_PENDING, avr_adc_trigger_notify, p);
}

static void
avr_adc_write_adcsra(
		struct avr_t * avr, avr_io_addr_t addr, uint8_t v, void * param)
{
	
	avr_adc_t * p = (avr_adc_t *)param;
	if (p->clock_gated)
		return;
	uint8_t aden = avr_regbit_get(avr, p->aden);

        if (p->adc.raised.reg == addr) {
                uint8_t mask;

                mask = 1 << p->adc.raised.bit;
                if (mask & v) {
                        // Clear interrupt flag on bit set.

                        avr_clear_interrupt(avr, &p->adc);
                        v &= ~mask;
                } else {
                        v |= (mask & avr->data[p->adsc.reg]);
                }
        }

	const uint8_t start_bit = 1 << p->adsc.bit;
	const int request_start = v & start_bit;
	v &= ~start_bit;
	if (p->converting)
		v |= start_bit; // ADSC stays set until completion or ADEN clear.
	avr_core_watch_write(avr, addr, v);
	const uint8_t new_aden = avr_regbit_get(avr, p->aden);
	if (!aden && new_aden) {
		// first conversion
		p->first = 1;
		p->prescale_start = avr->cycle;
		AVR_LOG(avr, LOG_TRACE, "ADC: Start AREF %d AVCC %d\n", avr->aref, avr->avcc);
	}
	if (aden && !new_aden) {
		// stop ADC

                avr_cycle_timer_cancel(avr, avr_adc_convert, p);
		avr_cycle_timer_cancel(avr, avr_adc_int_raise, p);
		avr_regbit_clear(avr, p->adsc);
		p->converting = 0;
        }
	if (request_start)
		avr_adc_start_manual(p);
	avr_adc_select_trigger(p);
}

void avr_adc_clock_gate(avr_adc_t * p, int gate)
{
	avr_t * avr = p->io.avr;
	if (!!gate == p->clock_gated)
		return;
	p->clock_gated = !!gate;
	if (gate) {
		p->gated_at = avr->cycle;
		p->gated_sample = avr_cycle_timer_status(avr, avr_adc_convert, p);
		p->gated_complete = avr_cycle_timer_status(avr, avr_adc_int_raise, p);
		avr_cycle_timer_cancel(avr, avr_adc_convert, p);
		avr_cycle_timer_cancel(avr, avr_adc_int_raise, p);
	} else {
		p->prescale_start += avr->cycle - p->gated_at;
		if (p->gated_sample)
			avr_cycle_timer_register(avr, p->gated_sample - 1, avr_adc_convert, p);
		if (p->gated_complete)
			avr_cycle_timer_register(avr, p->gated_complete - 1, avr_adc_int_raise, p);
	}
}

void avr_adc_sleep_start(avr_adc_t * p)
{
	avr_t * avr = p->io.avr;
	if (!avr_regbit_get(avr, p->aden) || avr_regbit_get(avr, p->adsc))
		return;
	uint8_t value = avr->data[p->r_adcsra] | (1 << p->adsc.bit);
	if (p->adc.raised.reg == p->r_adcsra)
		value &= ~(1 << p->adc.raised.bit);
	avr_adc_write_adcsra(avr, p->r_adcsra, value, p);
}

static void
avr_adc_write_adcsrb(
		struct avr_t * avr, avr_io_addr_t addr, uint8_t v, void * param)
{
	avr_adc_t * p = (avr_adc_t *)param;
	if (p->clock_gated)
		return;
	avr_core_watch_write(avr, addr, v);
	avr_adc_select_trigger(p);
}

static void
avr_adc_irq_notify(
		struct avr_irq_t * irq, uint32_t value, void * param)
{
	avr_adc_t * p = (avr_adc_t *)param;
	avr_t * avr = p->io.avr;

	if (irq->irq <= ADC_IRQ_ADC15) {
		p->adc_values[irq->irq] = value;
		return;
	}

	switch (irq->irq) {
		case ADC_IRQ_TEMP: {
			p->temp = value;
		}	break;
		case ADC_IRQ_IN_TRIGGER: {
			if (value && avr_regbit_get(avr, p->adate))
				avr_adc_start_conversion(p, avr->cycle, 1);
		}
                break;
	}
}

static void avr_adc_reset(avr_io_t * port)
{
	avr_adc_t * p = (avr_adc_t *)port;

	// stop ADC
	avr_cycle_timer_cancel(p->io.avr, avr_adc_convert, p);
	avr_cycle_timer_cancel(p->io.avr, avr_adc_int_raise, p);
	avr_regbit_clear(p->io.avr, p->adsc);
	p->clock_gated = p->read_status = 0;
	p->converting = p->trigger_high = 0;
	p->trigger_source = NULL;
	p->adts_mode = avr_adts_none;
	p->gated_sample = p->gated_complete = 0;

	for (int i = 0; i < ADC_IRQ_COUNT; i++)
		avr_irq_register_notify(p->io.irq + i, avr_adc_irq_notify, p);
}

static const char * irq_names[ADC_IRQ_COUNT] = {
	[ADC_IRQ_ADC0] = "16<adc0",
	[ADC_IRQ_ADC1] = "16<adc1",
	[ADC_IRQ_ADC2] = "16<adc2",
	[ADC_IRQ_ADC3] = "16<adc3",
	[ADC_IRQ_ADC4] = "16<adc4",
	[ADC_IRQ_ADC5] = "16<adc5",
	[ADC_IRQ_ADC6] = "16<adc6",
	[ADC_IRQ_ADC7] = "16<adc7",
	[ADC_IRQ_ADC8] = "16<adc0",
	[ADC_IRQ_ADC9] = "16<adc9",
	[ADC_IRQ_ADC10] = "16<adc10",
	[ADC_IRQ_ADC11] = "16<adc11",
	[ADC_IRQ_ADC12] = "16<adc12",
	[ADC_IRQ_ADC13] = "16<adc13",
	[ADC_IRQ_ADC14] = "16<adc14",
	[ADC_IRQ_ADC15] = "16<adc15",
	[ADC_IRQ_TEMP] = "16<temp",
	[ADC_IRQ_IN_TRIGGER] = "<trigger_in",
	[ADC_IRQ_OUT_TRIGGER] = ">trigger_out",
};

static	avr_io_t	_io = {
	.kind = "adc",
	.reset = avr_adc_reset,
	.irq_names = irq_names,
};

void avr_adc_init(avr_t * avr, avr_adc_t * p)
{
	p->io = _io;

	avr_register_io(avr, &p->io);
	avr_register_vector(avr, &p->adc);
	// allocate this module's IRQ
	avr_io_setirqs(&p->io, AVR_IOCTL_ADC_GETIRQ, ADC_IRQ_COUNT, NULL);

	avr_register_io_write(avr, p->r_adcsra, avr_adc_write_adcsra, p);
	// some ADCs don't have ADCSRB (atmega8/16/32)
	if (p->r_adcsrb)
		avr_register_io_write(avr, p->r_adcsrb, avr_adc_write_adcsrb, p);
	avr_register_io_read(avr, p->r_adcl, avr_adc_read_l, p);
	avr_register_io_read(avr, p->r_adch, avr_adc_read_h, p);
}
