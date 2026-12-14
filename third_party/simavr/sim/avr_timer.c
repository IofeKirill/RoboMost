/*
	avr_timer.c

	Handles the 8 bits and 16 bits AVR timer.
	Handles
	+ CDC
	+ Fast PWM

	Copyright 2008-2012 Michel Pollet <buserror@gmail.com>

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
#include <math.h>

#include "avr_timer.h"
#include "avr_ioport.h"
#include "sim_time.h"

enum {
	ASYNC_TCCR_B,
	ASYNC_TCCR_A,
	ASYNC_OCR_B,
	ASYNC_OCR_A,
	ASYNC_TCNT,
	ASYNC_BUSY = 0x1f,
	ASYNC_EXCLK = 0x40,
};

static void avr_timer_async_commit(avr_timer_t *p, uint64_t edge);
static int avr_timer_async_defer(avr_timer_t *p, unsigned update, uint8_t value);
static int avr_timer_async_pin_selected(avr_timer_t *p);
static void avr_timer_refresh_capture(avr_timer_t *p);

/*
 * The timers are /always/ 16 bits here, if the higher byte register
 * is specified it's just added.
 */
static uint16_t
_timer_get_ocr(
		avr_timer_t * p,
		int compi)
{
	return p->io.avr->data[p->comp[compi].r_ocr] |
			  (p->comp[compi].r_ocrh ?
					  (p->io.avr->data[p->comp[compi].r_ocrh] << 8) : 0);
}

static uint16_t
_timer_get_comp_ocr(
		struct avr_t * avr,
		avr_timer_comp_p comp)
{
	int ocrh = comp->r_ocrh;
	return avr->data[comp->r_ocr] |
		(ocrh ? (avr->data[ocrh] << 8) : 0);
}

static uint16_t
_timer_get_tcnt(
		avr_timer_t * p)
{
	return p->io.avr->data[p->r_tcnt] |
				(p->r_tcnth ? (p->io.avr->data[p->r_tcnth] << 8) : 0);
}

static uint16_t
_timer_get_icr(
		avr_timer_t * p)
{
	return p->io.avr->data[p->r_icr] |
				(p->r_tcnth ? (p->io.avr->data[p->r_icrh] << 8) : 0);
}

static int avr_timer_dual_mode(unsigned kind)
{
	return kind == avr_timer_wgm_dual_top || kind == avr_timer_wgm_dual_bottom;
}

static int avr_timer_dual_toggle(avr_timer_t *p, unsigned channel)
{
	return channel == AVR_TIMER_COMPA && p->mode.top == avr_timer_wgm_reg_ocra;
}

static void
avr_timer_update_compare_pin(avr_timer_t *p, uint8_t comp)
{
	avr_timer_comp_p channel = &p->comp[comp];
	unsigned source = p->name == '1' && comp == AVR_TIMER_COMPC ?
			AVR_IOPORT_OVERRIDE_TIMER1C : AVR_IOPORT_OVERRIDE_TIMER;
	const unsigned mode = avr_regbit_get(p->io.avr, channel->com);
	const int connected = mode != avr_timer_com_normal && (!p->dual.active ||
		mode != avr_timer_com_toggle || avr_timer_dual_toggle(p, comp));
	avr_ioport_override(channel->output_pin, source, connected,
			channel->output_level, AVR_IOPORT_DIRECTION_LATCH);
}

static void
avr_timer_emit_compare_level(avr_timer_t *p, uint8_t comp, uint8_t level, avr_cycle_count_t when)
{
	const uint8_t changed = p->comp[comp].output_level != level;
	p->comp[comp].output_level = level;
	avr_timer_update_compare_pin(p, comp);
	avr_raise_irq(p->io.irq + TIMER_IRQ_OUT_COMP + comp, level);
	if (changed && p->edge_observer.notify && avr_ioport_is_output(p->comp[comp].output_pin))
		p->edge_observer.notify(p->edge_observer.context, when);
}

static void avr_timer_dual_endpoints(avr_timer_t *p, avr_cycle_count_t when)
{
	for (unsigned channel = 0; channel < AVR_TIMER_COMP_COUNT; ++channel) {
		const unsigned mode = avr_regbit_get(p->io.avr, p->comp[channel].com);
		const uint16_t compare = p->dual.ocr[channel];
		if (mode >= avr_timer_com_clear && (compare == 0 || compare == p->tov_top))
			avr_timer_emit_compare_level(p, channel, !!compare ^ (mode == avr_timer_com_set), when);
	}
}

static void avr_timer_dual_transfer(avr_timer_t *p, avr_cycle_count_t when)
{
	for (unsigned channel = 0; channel < AVR_TIMER_COMP_COUNT; ++channel) {
		if (!p->comp[channel].r_ocr)
			continue;
		const uint16_t compare = _timer_get_ocr(p, channel);
		if (p->dual.ocr[channel] != compare) {
			p->dual.ocr[channel] = compare;
			avr_raise_irq(p->io.irq + TIMER_IRQ_OUT_PWM0 + channel, compare);
		}
	}
	if (p->mode.top == avr_timer_wgm_reg_ocra)
		p->tov_top = p->dual.ocr[AVR_TIMER_COMPA];
	avr_timer_dual_endpoints(p, when);
}

static uint32_t avr_timer_dual_limit(avr_timer_t *p)
{
	if (p->dual.down)
		return 0;
	if (p->dual.counter <= p->tov_top)
		return p->tov_top;
	/* An unbuffered ICR or TCNT write can put the count above TOP. */
	return p->r_tcnth ? 0x10000 : 0x100;
}

static uint32_t avr_timer_dual_next(avr_timer_t *p)
{
	if (p->dual.pending_compare)
		return 1;
	const uint32_t count = p->dual.counter;
	const uint32_t limit = avr_timer_dual_limit(p);
	uint32_t ticks = p->dual.down ? count : limit - count;
	for (unsigned channel = 0; channel < AVR_TIMER_COMP_COUNT; ++channel) {
		const uint16_t compare = p->dual.ocr[channel];
		if (!p->comp[channel].r_ocr)
			continue;
		if (p->dual.down && compare < count && count - compare < ticks)
			ticks = count - compare;
		if (!p->dual.down && compare > count && compare - count < ticks)
			ticks = compare - count;
	}
	return ticks ? ticks : 1;
}

static void avr_timer_dual_step(avr_timer_t *p, uint32_t ticks, avr_cycle_count_t when)
{
	avr_t *avr = p->io.avr;
	const uint8_t down = p->dual.down;
	const uint32_t limit = avr_timer_dual_limit(p);
	uint32_t count = p->dual.counter;
	if (down)
		count -= count < ticks ? count : ticks;
	else
		count += limit - count < ticks ? limit - count : ticks;
	const uint8_t top = !down && count == p->tov_top;
	const uint8_t wrap = count == (p->r_tcnth ? 0x10000 : 0x100);
	const uint8_t bottom = (count == 0 && (down || top)) || wrap;
	p->dual.counter = wrap ? 0 : count;
	const uint8_t pending = p->dual.suppress_compare ? 0 : p->dual.pending_compare;
	p->dual.pending_compare = 0;

	for (unsigned channel = 0; channel < AVR_TIMER_COMP_COUNT; ++channel) {
		const uint16_t compare = p->dual.ocr[channel];
		if (pending & (1U << channel))
			avr_raise_interrupt(avr, &p->comp[channel].interrupt);
		if (!p->comp[channel].r_ocr || compare != p->dual.counter)
			continue;
		if (top && avr_timer_dual_toggle(p, channel))
			avr_raise_interrupt(avr, &p->comp[channel].interrupt);
		else
			p->dual.pending_compare |= 1U << channel;
		const unsigned mode = avr_regbit_get(avr, p->comp[channel].com);
		if (mode == avr_timer_com_toggle && top && avr_timer_dual_toggle(p, channel))
			avr_timer_emit_compare_level(p, channel, !p->comp[channel].output_level, when);
		else if (mode >= avr_timer_com_clear && compare && compare != p->tov_top)
			avr_timer_emit_compare_level(p, channel, down ^ (mode == avr_timer_com_set), when);
	}
	p->dual.suppress_compare = 0;
	if (top && p->mode.top == avr_timer_wgm_reg_icr)
		avr_raise_interrupt(avr, &p->icr);
	if (bottom)
		avr_raise_interrupt(avr, &p->overflow);
	if ((top && p->mode.kind == avr_timer_wgm_dual_top) ||
			(bottom && p->mode.kind == avr_timer_wgm_dual_bottom))
		avr_timer_dual_transfer(p, when);
	if (bottom)
		p->dual.down = 0;
	else if (top)
		p->dual.down = 1;
}

static avr_cycle_count_t avr_timer_dual_deadline(avr_timer_t *p, uint32_t ticks)
{
	return (avr_cycle_count_t)ceil(p->dual.anchor + p->dual.tick_cycles * ticks - 1e-9);
}

static avr_cycle_count_t avr_timer_dual_tick(avr_t *avr, avr_cycle_count_t when, void *param)
{
	(void)avr;
	avr_timer_t *p = param;
	if (p->clock_gate || !p->dual.active || !p->dual.tick_cycles)
		return 0;
	const uint32_t ticks = avr_timer_dual_next(p);
	p->dual.anchor += ticks * p->dual.tick_cycles;
	avr_timer_dual_step(p, ticks, when);
	return avr_timer_dual_deadline(p, avr_timer_dual_next(p));
}

static void avr_timer_dual_schedule(avr_timer_t *p)
{
	avr_t *avr = p->io.avr;
	avr_cycle_timer_cancel(avr, avr_timer_dual_tick, p);
	if (p->dual.tick_cycles && !p->clock_gate) {
		const avr_cycle_count_t deadline = avr_timer_dual_deadline(p, avr_timer_dual_next(p));
		avr_cycle_timer_register(avr, deadline > avr->cycle ? deadline - avr->cycle : 0,
			avr_timer_dual_tick, p);
	}
}

static uint32_t avr_timer_dual_elapsed(avr_timer_t *p, avr_cycle_count_t now)
{
	if (!p->dual.tick_cycles || now <= p->dual.anchor)
		return 0;
	const double ticks = (now - p->dual.anchor) / p->dual.tick_cycles;
	const uint32_t event = avr_timer_dual_next(p);
	/* Service compare/overflow events in their timer callback. */
	return ticks < event ? (uint32_t)ticks : event - 1;
}

static uint16_t avr_timer_dual_count(avr_timer_t *p, avr_cycle_count_t now)
{
	const uint32_t ticks = avr_timer_dual_elapsed(p, now);
	return p->dual.down ? p->dual.counter - ticks : p->dual.counter + ticks;
}

static void avr_timer_dual_top_changed(avr_timer_t *p)
{
	avr_t *avr = p->io.avr;
	const avr_cycle_count_t now = p->clock_gate ? p->gated_at : avr->cycle;
	const uint32_t ticks = avr_timer_dual_elapsed(p, now);
	p->dual.counter = avr_timer_dual_count(p, now);
	p->dual.anchor += ticks * p->dual.tick_cycles;
	if (ticks)
		p->dual.suppress_compare = 0;
	p->tov_top = _timer_get_icr(p);
	avr_timer_dual_endpoints(p, avr->cycle);
	avr_timer_dual_schedule(p);
}

static avr_cycle_count_t
avr_timer_comp(
		avr_timer_t *p,
		avr_cycle_count_t when,
		uint8_t comp)
{
	avr_t * avr = p->io.avr;
	avr_raise_interrupt(avr, &p->comp[comp].interrupt);

	// check output compare mode and set/clear pins
	uint8_t mode = avr_regbit_get(avr, p->comp[comp].com);
	switch (mode) {
		case avr_timer_com_normal: // Normal mode OCnA disconnected
			break;
		case avr_timer_com_toggle: // Toggle OCnA on compare match
			avr_timer_emit_compare_level(p, comp, !p->comp[comp].output_level, when);
			break;
		case avr_timer_com_clear:
			avr_timer_emit_compare_level(p, comp, 0, when);
			break;
		case avr_timer_com_set:
			avr_timer_emit_compare_level(p, comp, 1, when);
			break;
	}

	return p->tov_cycles ? 0 :
				p->comp[comp].comp_cycles ?
						when + p->comp[comp].comp_cycles : 0;
}

static void
avr_timer_comp_on_tov(
		avr_timer_t *p,
		avr_cycle_count_t when,
		uint8_t comp)
{
	avr_t * avr = p->io.avr;

	// check output compare mode and set/clear pins
	uint8_t mode = avr_regbit_get(avr, p->comp[comp].com);
	switch (mode) {
		case avr_timer_com_normal: // Normal mode
			break;
		case avr_timer_com_toggle: // toggle on compare match => on tov do nothing
			break;
		case avr_timer_com_clear: // clear on compare match => set on tov
			avr_timer_emit_compare_level(p, comp, 1, when);
			break;
		case avr_timer_com_set: // set on compare match => clear on tov
			avr_timer_emit_compare_level(p, comp, 0, when);
			break;
	}
}

static avr_cycle_count_t
avr_timer_compa(
		struct avr_t * avr,
		avr_cycle_count_t when,
		void * param)
{
	return avr_timer_comp((avr_timer_t*)param, when, AVR_TIMER_COMPA);
}

static avr_cycle_count_t
avr_timer_compb(
		struct avr_t * avr,
		avr_cycle_count_t when,
		void * param)
{
	return avr_timer_comp((avr_timer_t*)param, when, AVR_TIMER_COMPB);
}

static avr_cycle_count_t
avr_timer_compc(
		struct avr_t * avr,
		avr_cycle_count_t when,
		void * param)
{
	return avr_timer_comp((avr_timer_t*)param, when, AVR_TIMER_COMPC);
}

static void
avr_timer_irq_ext_clock(
		struct avr_irq_t * irq,
		uint32_t value,
		void * param)
{
	avr_timer_t * p = (avr_timer_t *)param;
	avr_t * avr = p->io.avr;

	if (!(irq->value & 1) && (value & 1) && avr_timer_async_pin_selected(p)) {
		const int running = p->cs_div_value != 0;
		const int resetting = p->async_prescaler_reset_edge == (uint64_t)p->async_anchor_edge + 1;
		avr_timer_async_commit(p, ++p->async_anchor_edge);
		if (!running || !p->cs_div_value || p->clock_gate || resetting ||
				++p->async_prescaler < p->cs_div_value)
			return;
		p->async_prescaler = 0;
	} else if (p->async_clock_pin.reg || p->clock_gate ||
			(p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_VIRT) ||
			(!p->tov_top && !p->dual.active))
		return;			// we are clocked internally (actually should never come here)

	int bing = 0;
	if (p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_EDGE) { // clock on rising edge
		if (!irq->value && value)
			bing++;
	} else {	// clock on falling edge
		if (irq->value && !value)
			bing++;
	}
	if (!bing)
		return;
	if (p->dual.active) {
		if (p->cs_div_value)
			avr_timer_dual_step(p, 1, avr->cycle);
		return;
	}

	//AVR_LOG(avr, LOG_TRACE, "%s Timer%c tick, tcnt=%i\n", __func__, p->name, p->tov_base);

	p->ext_clock_flags |= AVR_TIMER_EXTCLK_FLAG_STARTED;

	static const avr_cycle_timer_t dispatch[AVR_TIMER_COMP_COUNT] =
		{ avr_timer_compa, avr_timer_compb, avr_timer_compc };

	int overflow = 0;
	/**
	  *
	  * Datasheet excerpt (Compare Match Output Unit):
	  * "The 16-bit comparator continuously compares TCNT1 with the Output Compare Regis-
		ter (OCR1x). If TCNT equals OCR1x the comparator signals a match. A match will set
		the Output Compare Flag (OCF1x) at the next timer clock cycle. If enabled (OCIE1x =
		1), the Output Compare Flag generates an output compare interrupt."
		Thus, comparators should go before incementing the counter to use counter value
		from the previous cycle.
	*/
	for (int compi = 0; compi < AVR_TIMER_COMP_COUNT; compi++) {
		if (p->wgm_op_mode_kind != avr_timer_wgm_ctc) {
			if ((p->mode.top == avr_timer_wgm_reg_ocra) && (compi == 0))
				continue; // ocra used to define TOP
		}
		if (p->comp[compi].comp_cycles && (p->tov_base == p->comp[compi].comp_cycles)) {
				dispatch[compi](avr, avr->cycle, param);
			if (p->wgm_op_mode_kind == avr_timer_wgm_ctc)
				p->tov_base = 0;
		}
	}

	switch (p->wgm_op_mode_kind) {
		case avr_timer_wgm_fc_pwm:	// in the avr_timer_write_ocr comment "OCR is not used here" - why?
		case avr_timer_wgm_pwm:
			if ((p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_REVDIR) != 0) {
				--p->tov_base;
				if (p->tov_base == 0) {
					// overflow occured
					p->ext_clock_flags &= ~AVR_TIMER_EXTCLK_FLAG_REVDIR; // restore forward count direction
					overflow = 1;
				}
			}
			else {
				if (++p->tov_base >= p->tov_top) {
					p->ext_clock_flags |= AVR_TIMER_EXTCLK_FLAG_REVDIR; // prepare to count down
				}
			}
			break;
		case avr_timer_wgm_fast_pwm:
			if (++p->tov_base == p->tov_top) {
				overflow = 1;
				if (p->mode.top == avr_timer_wgm_reg_icr)
					avr_raise_interrupt(avr, &p->icr);
				else if (p->mode.top == avr_timer_wgm_reg_ocra)
					avr_raise_interrupt(avr, &p->comp[0].interrupt);
			}
			else if (p->tov_base > p->tov_top) {
				p->tov_base = 0;
			}
			break;
		case avr_timer_wgm_ctc:
			{
				int max = (1 << p->wgm_op[0].size)-1;
				if (++p->tov_base > max) {
					// overflow occured
					p->tov_base = 0;
					overflow = 1;
				}
			}
			break;
		default:
			if (++p->tov_base > p->tov_top) {
				// overflow occured
				p->tov_base = 0;
				overflow = 1;
			}
			break;
	}

	if (overflow) {
		for (int compi = 0; compi < AVR_TIMER_COMP_COUNT; compi++) {
			if (p->comp[compi].comp_cycles) {
				if (p->mode.top == avr_timer_wgm_reg_ocra && compi == 0)
					continue;
				avr_timer_comp_on_tov(p, avr->cycle, compi);
			}
		}
		avr_raise_interrupt(avr, &p->overflow);
	}

}

static void avr_timer_bind_clock_pin(avr_timer_t *p, int physical_clock)
{
	avr_ioport_getirq_t req = {.bit = p->ext_clock_pin};
	if (avr_ioctl(p->io.avr, AVR_IOCTL_IOPORT_GETIRQ_REGBIT, &req) > 0) {
		if (physical_clock)
			avr_irq_register_notify(req.irq[0], avr_timer_irq_ext_clock, p);
		else
			avr_irq_unregister_notify(req.irq[0], avr_timer_irq_ext_clock, p);
	}
}

static void avr_timer_dual_clock(avr_timer_t *p, double scale)
{
	avr_t *avr = p->io.avr;
	const unsigned flags = p->ext_clock_flags;
	const int external = flags & (AVR_TIMER_EXTCLK_FLAG_AS2 | AVR_TIMER_EXTCLK_FLAG_TN);
	const int virtual_clock = external && (flags & AVR_TIMER_EXTCLK_FLAG_VIRT);
	const int physical_clock = external && !virtual_clock;
	double cycles = physical_clock ? 0 : p->cs_div_value;
	if (virtual_clock)
		cycles = p->ext_clock > 0 ? cycles * avr->frequency / p->ext_clock : 0;
	const avr_cycle_count_t now = p->clock_gate ? p->gated_at : avr->cycle;
	p->dual.anchor = now - (now - p->dual.anchor) * scale;
	p->dual.tick_cycles = cycles;
	avr_timer_bind_clock_pin(p, physical_clock && p->cs_div_value);
	avr_timer_dual_schedule(p);
}

// timer overflow
static avr_cycle_count_t
avr_timer_tov(
		struct avr_t * avr,
		avr_cycle_count_t when,
		void * param)
{
	avr_timer_t * p = (avr_timer_t *)param;
	int start = p->tov_base == 0;

	avr_cycle_count_t next = when;
	if (((p->ext_clock_flags & (AVR_TIMER_EXTCLK_FLAG_AS2 | AVR_TIMER_EXTCLK_FLAG_TN)) != 0)
			&& (p->tov_cycles_fract != 0.0f)) {
		p->phase_accumulator += p->tov_cycles_fract;
		if (p->phase_accumulator >= 1.0f) {
			++next;
			p->phase_accumulator -= 1.0f;
		} else if (p->phase_accumulator <= -1.0f) {
			--next;
			p->phase_accumulator += 1.0f;
		}
	}

	if (!start) {
		if (p->mode.kind != avr_timer_wgm_ctc ||
				p->tov_top == (1u << p->wgm_op[0].size) - 1)
			avr_raise_interrupt(avr, &p->overflow);
		if (p->mode.top == avr_timer_wgm_reg_icr)
			avr_raise_interrupt(avr, &p->icr);
	}
	p->tov_base = when;

	static const avr_cycle_timer_t dispatch[AVR_TIMER_COMP_COUNT] =
		{ avr_timer_compa, avr_timer_compb, avr_timer_compc };

	for (int compi = 0; compi < AVR_TIMER_COMP_COUNT; compi++) {
		if (p->comp[compi].comp_cycles) {
			if (p->comp[compi].comp_cycles < p->tov_cycles && p->comp[compi].comp_cycles >= (avr->cycle - when)) {
				avr_timer_comp_on_tov(p, when, compi);
				avr_cycle_timer_register(avr,
					p->comp[compi].comp_cycles - (avr->cycle - next),
					dispatch[compi], p);
			} else if (p->tov_cycles == p->comp[compi].comp_cycles && !start)
				dispatch[compi](avr, when, param);
		}
	}

	return next + p->tov_cycles;
}

static uint16_t
avr_timer_tcnt_at(avr_timer_t *p, avr_cycle_count_t cycle)
{
	if (p->dual.active)
		return avr_timer_dual_count(p, p->clock_gate ? p->gated_at : cycle);
	if (!(p->ext_clock_flags & (AVR_TIMER_EXTCLK_FLAG_TN | AVR_TIMER_EXTCLK_FLAG_AS2)) ||
			(p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_VIRT)
			) {
		if (p->tov_cycles) {
			const int64_t when = (p->clock_gate ? p->gated_at : cycle) - p->tov_base;

			return when > 0 ? (when * (((uint32_t)p->tov_top)+1)) / p->tov_cycles : 0;
		}
	}
	else {
		if (p->tov_top && (!p->async_clock_pin.reg || p->cs_div_value))
			return p->tov_base;
	}
	return (p->async_clock_pin.reg || p->atomic_16bit) ? _timer_get_tcnt(p) : 0;
}

static uint16_t _avr_timer_get_current_tcnt(avr_timer_t *p)
{
	return avr_timer_tcnt_at(p, p->io.avr->cycle);
}

static uint8_t
avr_timer_tcnt_read(
		struct avr_t * avr,
		avr_io_addr_t addr,
		void * param)
{
	avr_timer_t * p = (avr_timer_t *)param;
	// made to trigger potential watchpoints

	uint16_t tcnt = _avr_timer_get_current_tcnt(p);

	avr->data[p->r_tcnt] = tcnt;
	if (p->r_tcnth)
		avr->data[p->r_tcnth] = tcnt >> 8;
	if (p->atomic_16bit)
		p->temp_high = tcnt >> 8;

	return avr_core_watch_read(avr, addr);
}

static void
avr_timer_high_write(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_timer_t *p = param;
	if (!(p->clock_gate & ~AVR_TIMER_GATE_SYNC))
		p->temp_high = value;
}

static uint8_t
avr_timer_high_read(avr_t *avr, avr_io_addr_t addr, void *param)
{
	avr_timer_t *p = param;
	return p->temp_high;
}

static uint8_t
avr_timer_icr_read(avr_t *avr, avr_io_addr_t addr, void *param)
{
	avr_timer_t *p = param;
	p->temp_high = avr->data[p->r_icrh];
	return avr_core_watch_read(avr, addr);
}

static inline void
avr_timer_cancel_all_cycle_timers(
		struct avr_t * avr,
		avr_timer_t *timer,
		const uint8_t clear_timers)
{
	if(clear_timers) {
		for (int compi = 0; compi < AVR_TIMER_COMP_COUNT; compi++)
			timer->comp[compi].comp_cycles = 0;
		timer->tov_cycles = 0;
	}


	avr_cycle_timer_cancel(avr, avr_timer_tov, timer);
	avr_cycle_timer_cancel(avr, avr_timer_compa, timer);
	avr_cycle_timer_cancel(avr, avr_timer_compb, timer);
	avr_cycle_timer_cancel(avr, avr_timer_compc, timer);
	avr_cycle_timer_cancel(avr, avr_timer_dual_tick, timer);
}

void avr_timer_clock_gate(avr_timer_t * p, uint8_t reason, int gate)
{
	static const avr_cycle_timer_t callbacks[] = {
		avr_timer_tov, avr_timer_compa, avr_timer_compb, avr_timer_compc
	};
	avr_t * avr = p->io.avr;
	const uint8_t before = p->clock_gate;
	p->clock_gate = gate ? before | reason : before & ~reason;
	if (p->dual.active) {
		if (!before && p->clock_gate) {
			p->gated_at = avr->cycle;
			avr_cycle_timer_cancel(avr, avr_timer_dual_tick, p);
		} else if (before && !p->clock_gate) {
			p->dual.anchor += avr->cycle - p->gated_at;
			avr_timer_dual_schedule(p);
		}
	} else if (!before && p->clock_gate) {
		p->gated_at = avr->cycle;
		for (unsigned i = 0; i < ARRAY_SIZE(callbacks); ++i) {
			p->gated_timer[i] = avr_cycle_timer_status(avr, callbacks[i], p);
			avr_cycle_timer_cancel(avr, callbacks[i], p);
		}
	} else if (before && !p->clock_gate) {
		if (p->tov_cycles)
			p->tov_base += avr->cycle - p->gated_at;
		for (unsigned i = 0; i < ARRAY_SIZE(callbacks); ++i)
			if (p->gated_timer[i])
				avr_cycle_timer_register(avr, p->gated_timer[i] - 1, callbacks[i], p);
	}
	if (p->icnc.reg && (!before != !p->clock_gate))
		avr_timer_refresh_capture(p);
}

static void
avr_timer_apply_write(avr_timer_t *p, avr_io_write_t write, avr_io_addr_t addr, uint8_t value, void *param)
{
	/* TSM allows timer register writes at the frozen clock phase. */
	const int sync_held = p->clock_gate == AVR_TIMER_GATE_SYNC;
	if (sync_held)
		avr_timer_clock_gate(p, AVR_TIMER_GATE_SYNC, 0);
	write(p->io.avr, addr, value, param);
	if (sync_held)
		avr_timer_clock_gate(p, AVR_TIMER_GATE_SYNC, 1);
}

static void
avr_timer_set_counter(avr_timer_t *p, uint16_t tcnt)
{
	avr_t *avr = p->io.avr;
	if (p->dual.active) {
		p->dual.anchor += avr_timer_dual_elapsed(p, avr->cycle) * p->dual.tick_cycles;
		p->dual.counter = tcnt;
		if (!tcnt)
			p->dual.down = 0;
		else if (tcnt == p->tov_top)
			p->dual.down = 1;
		p->dual.suppress_compare = 1;
		avr_timer_dual_schedule(p);
		return;
	}

	const int exact_counter = p->async_clock_pin.reg || p->atomic_16bit;
	if (exact_counter && !p->cs_div_value)
		return;
	if (!p->tov_top && !avr_timer_async_pin_selected(p))
		return;

	if (!exact_counter && tcnt >= p->tov_top)
		tcnt = 0;
	if (exact_counter && !avr_timer_async_pin_selected(p) && tcnt > p->tov_top)
		tcnt = 0;

	if (!(p->ext_clock_flags & (AVR_TIMER_EXTCLK_FLAG_TN | AVR_TIMER_EXTCLK_FLAG_AS2)) ||
			(p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_VIRT)
			) {
		// internal or virtual clock

		// this involves some magicking
		// cancel the current timers, recalculate the "base" we should be at, reset the
		// timer base as it should, and re-schedule the timers using that base.

		avr_timer_cancel_all_cycle_timers(avr, p, 0);

		uint64_t cycles = exact_counter ?
			(tcnt * p->tov_cycles + p->tov_top) / (p->tov_top + 1) :
			(tcnt * p->tov_cycles) / p->tov_top;

		//	printf("%s-%c %d/%d -- cycles %d/%d\n", __FUNCTION__, p->name, tcnt, p->tov_top, (uint32_t)cycles, (uint32_t)p->tov_cycles);

		// this reset the timers bases to the new base
		if (p->tov_cycles > 1) {
			avr_cycle_timer_register(avr, p->tov_cycles - cycles, avr_timer_tov, p);
			p->tov_base = 0;
			avr_timer_tov(avr, avr->cycle - cycles, p);
		}

		//	tcnt = ((avr->cycle - p->tov_base) * p->tov_top) / p->tov_cycles;
		//	printf("%s-%c new tnt derive to %d\n", __FUNCTION__, p->name, tcnt);
	}
	else {
		// clocked externally
		p->tov_base = tcnt;
	}
}

static void
avr_timer_apply_tcnt(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_timer_t *p = param;
	if (p->clock_gate)
		return;
	if (p->atomic_16bit)
		avr->data[p->r_tcnth] = p->temp_high;
	avr_core_watch_write(avr, addr, value);
	avr_timer_set_counter(p, _timer_get_tcnt(p));
}

static void
avr_timer_tcnt_write(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_timer_t *p = param;
	if (!avr_timer_async_defer(p, ASYNC_TCNT, value))
		avr_timer_apply_write(p, avr_timer_apply_tcnt, addr, value, param);
}

static void
avr_timer_configure(
		avr_timer_t * p,
		uint32_t prescaler,
		uint32_t top,
		uint8_t reset)
{
	p->tov_top = top;

	avr_t * avr = p->io.avr;
	float resulting_clock = 0.0f; // used only for trace
	float tov_cycles_exact = 0;

	uint8_t as2 = p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_AS2;
	uint8_t use_ext_clock = as2 || (p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_TN);
	uint8_t virt_ext_clock = use_ext_clock && (p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_VIRT);

	if (!use_ext_clock) {
		if (prescaler != 0)
			resulting_clock = (float)avr->frequency / prescaler;
		p->tov_cycles = prescaler * (top+1);
		p->tov_cycles_fract = 0.0f;
		tov_cycles_exact = p->tov_cycles;
	} else {
		if (!virt_ext_clock) {
			p->tov_cycles = 0;
			p->tov_cycles_fract = 0.0f;
		} else {
			if (prescaler != 0)
				resulting_clock = p->ext_clock / prescaler;
			tov_cycles_exact = (float)avr->frequency / p->ext_clock * prescaler * (top+1);
			// p->tov_cycles = round(tov_cycles_exact); -- don't want libm!
			p->tov_cycles = tov_cycles_exact + .5f; // Round to integer
			p->tov_cycles_fract = tov_cycles_exact - p->tov_cycles;
		}
	}

	if (p->trace) {
		if (!use_ext_clock || virt_ext_clock) {
			// clocked internally
			AVR_LOG(avr, LOG_TRACE, "TIMER: %s-%c TOP %.2fHz = %d cycles = %dusec\n", // TOP there means Timer Overflows Persec ?
					__FUNCTION__, p->name, ((float)avr->frequency / tov_cycles_exact),
					(int)p->tov_cycles, (int)avr_cycles_to_usec(avr, p->tov_cycles));
		} else {
			// clocked externally from the Tn pin
			AVR_LOG(avr, LOG_TRACE, "TIMER: %s-%c use ext clock, TOP=%d\n",
					__FUNCTION__, p->name, (int)p->tov_top
					);
		}
	}

	for (int compi = 0; compi < AVR_TIMER_COMP_COUNT; compi++) {
		if (!p->comp[compi].r_ocr)
			continue;
		uint32_t ocr = _timer_get_ocr(p, compi);
		//uint32_t comp_cycles = clock * (ocr + 1);
		uint32_t comp_cycles;
		if (virt_ext_clock)
			// Compare at TOP is the overflow boundary, even when its
			// CPU-cycle conversion is fractional.
			comp_cycles = ocr == top ? p->tov_cycles :
				(uint32_t)((float)avr->frequency / p->ext_clock * prescaler * (ocr+1));
		else
			comp_cycles = prescaler * (ocr + 1);

		p->comp[compi].comp_cycles = 0;

		if (p->trace & (avr_timer_trace_compa << compi)) {
			if (!use_ext_clock || virt_ext_clock) {
				printf("%s-%c clock %f top %d OCR%c %d\n", __FUNCTION__, p->name,
					resulting_clock, top, 'A'+compi, ocr);
			} else {
				AVR_LOG(avr, LOG_TRACE, "%s timer%c clock via ext pin, TOP=%d OCR%c=%d\n",
						__FUNCTION__, p->name, top, 'A'+compi, ocr);
			}
		}
		if (ocr <= top) {
			p->comp[compi].comp_cycles = comp_cycles;

			if (p->trace & (avr_timer_trace_compa << compi)) printf(
					"TIMER: %s-%c %c %.2fHz = %d cycles\n",
					__FUNCTION__, p->name,
					'A'+compi, resulting_clock / (ocr+1),
					(int)comp_cycles);
		}
	}

	if (!use_ext_clock || virt_ext_clock) {
		if (p->tov_cycles > 1) {
			if (reset) {
				avr_cycle_timer_register(avr, p->tov_cycles, avr_timer_tov, p);
				// calling it once, with when == 0 tells it to arm the A/B/C timers if needed
				p->tov_base = 0;
				avr_timer_tov(avr, avr->cycle, p);
				p->phase_accumulator = 0.0f;
			} else {
				uint64_t orig_tov_base = p->tov_base;
				avr_cycle_timer_register(avr, p->tov_cycles - (avr->cycle - orig_tov_base), avr_timer_tov, p);
				// calling it once, with when == 0 tells it to arm the A/B/C timers if needed
				p->tov_base = 0;
				avr_timer_tov(avr, orig_tov_base, p);
			}
		}
	} else {
		if (reset)
			p->tov_base = 0;
	}

	if (reset) {
		avr_ioport_getirq_t req = {
			.bit = p->ext_clock_pin
		};
		if (avr_ioctl(p->io.avr, AVR_IOCTL_IOPORT_GETIRQ_REGBIT, &req) > 0) {
			// got an IRQ for the Tn input clock pin
			if (use_ext_clock && !virt_ext_clock) {
				if (p->trace)
					AVR_LOG(p->io.avr, LOG_TRACE, "%s: timer%c connecting T%c pin IRQ %d\n", __FUNCTION__, p->name, p->name, req.irq[0]->irq);
				avr_irq_register_notify(req.irq[0], avr_timer_irq_ext_clock, p);
			} else {
				if (p->trace)
					AVR_LOG(p->io.avr, LOG_TRACE, "%s: timer%c disconnecting T%c pin IRQ %d\n", __FUNCTION__, p->name, p->name, req.irq[0]->irq);
				avr_irq_unregister_notify(req.irq[0], avr_timer_irq_ext_clock, p);
			}
		}
	}

}

static void
avr_timer_reconfigure(
		avr_timer_t * p, uint8_t reset)
{
	avr_t * avr = p->io.avr;
	if (p->dual.active) {
		avr_timer_dual_clock(p, 1);
		return;
	}

	// cancel everything
	avr_timer_cancel_all_cycle_timers(avr, p, 1);

	switch (p->wgm_op_mode_kind) {
		case avr_timer_wgm_normal:
			avr_timer_configure(p, p->cs_div_value, p->wgm_op_mode_size, reset);
			break;
		case avr_timer_wgm_fc_pwm:
			avr_timer_configure(p, p->cs_div_value, p->wgm_op_mode_size, reset);
			break;
		case avr_timer_wgm_ctc:
			avr_timer_configure(p, p->cs_div_value,
				p->mode.top == avr_timer_wgm_reg_icr ? _timer_get_icr(p) : _timer_get_ocr(p, AVR_TIMER_COMPA),
				reset);
			break;
		case avr_timer_wgm_pwm: {
			uint16_t top = (p->mode.top == avr_timer_wgm_reg_ocra) ?
				_timer_get_ocr(p, AVR_TIMER_COMPA) : _timer_get_icr(p);
			avr_timer_configure(p, p->cs_div_value, top, reset);
		}	break;
		case avr_timer_wgm_fast_pwm: {
			uint16_t top = p->wgm_op_mode_size;
			if (p->mode.top == avr_timer_wgm_reg_icr)
				top = _timer_get_icr(p);
			else if (p->mode.top == avr_timer_wgm_reg_ocra)
				top = _timer_get_ocr(p, AVR_TIMER_COMPA);
			avr_timer_configure(p, p->cs_div_value, top, reset);
		}	break;
		case avr_timer_wgm_none:
			avr_timer_configure(p, p->cs_div_value, p->wgm_op_mode_size, reset);
			break;
		default: {
			uint8_t mode = avr_regbit_get_array(avr, p->wgm, ARRAY_SIZE(p->wgm));
			AVR_LOG(avr, LOG_WARNING, "TIMER: %s-%c unsupported timer mode wgm=%d (%d)\n",
					__FUNCTION__, p->name, mode, p->mode.kind);
		}
	}
}

static void
avr_timer_apply_icr(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_timer_t *p = param;
	const uint8_t mode = avr_regbit_get_array(avr, p->wgm, ARRAY_SIZE(p->wgm));
	if (p->clock_gate || p->wgm_op[mode].top != avr_timer_wgm_reg_icr)
		return;
	const uint16_t counter = _avr_timer_get_current_tcnt(p);
	if (p->atomic_16bit)
		avr->data[p->r_icrh] = p->temp_high;
	avr_core_watch_write(avr, addr, value);
	if (p->dual.active)
		avr_timer_dual_top_changed(p);
	else if (p->cs_div_value)
		avr_timer_reconfigure(p, _timer_get_icr(p) < counter);
}

static void
avr_timer_write_icr(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_timer_apply_write(param, avr_timer_apply_icr, addr, value, param);
}

static void
avr_timer_apply_ocr(
		struct avr_t * avr,
		avr_io_addr_t addr,
		uint8_t v,
		void * param)
{
	avr_timer_comp_p comp = (avr_timer_comp_p)param;
	avr_timer_t *timer = comp->timer;
	if (timer->clock_gate)
		return;
	uint16_t oldv;

	/* check to see if the OCR values actually changed */
	oldv = _timer_get_comp_ocr(avr, comp);
	if (timer->atomic_16bit && comp->r_ocrh)
		avr->data[comp->r_ocrh] = timer->temp_high;
	avr_core_watch_write(avr, addr, v);
	if (timer->dual.active)
		return;
	if (timer->async_clock_pin.reg && !timer->cs_div_value)
		return;

	switch (timer->wgm_op_mode_kind) {
		case avr_timer_wgm_normal:
			avr_timer_reconfigure(timer, 0);
			break;
		case avr_timer_wgm_fc_pwm:	// OCR is not used here
			avr_timer_reconfigure(timer, 0);
			break;
		case avr_timer_wgm_ctc:
			avr_timer_reconfigure(timer, 0);
			break;
		case avr_timer_wgm_pwm:
			if (timer->mode.top != avr_timer_wgm_reg_ocra) {
				avr_raise_irq(timer->io.irq + TIMER_IRQ_OUT_PWM0, _timer_get_ocr(timer, AVR_TIMER_COMPA));
			} else {
				avr_timer_reconfigure(timer, 0); // if OCRA is the top, reconfigure needed
			}
			avr_raise_irq(timer->io.irq + TIMER_IRQ_OUT_PWM1, _timer_get_ocr(timer, AVR_TIMER_COMPB));
			if (sizeof(timer->comp)>2)
				avr_raise_irq(timer->io.irq + TIMER_IRQ_OUT_PWM2, _timer_get_ocr(timer, AVR_TIMER_COMPC));
			break;
		case avr_timer_wgm_fast_pwm:
			if (oldv != _timer_get_comp_ocr(avr, comp))
				avr_timer_reconfigure(timer, 0);
			avr_raise_irq(timer->io.irq + TIMER_IRQ_OUT_PWM0,
					_timer_get_ocr(timer, AVR_TIMER_COMPA));
			avr_raise_irq(timer->io.irq + TIMER_IRQ_OUT_PWM1,
					_timer_get_ocr(timer, AVR_TIMER_COMPB));
			if (sizeof(timer->comp)>2)
				avr_raise_irq(timer->io.irq + TIMER_IRQ_OUT_PWM2,
						_timer_get_ocr(timer, AVR_TIMER_COMPC));
			break;
		default:
			AVR_LOG(avr, LOG_WARNING, "TIMER: %s-%c mode %d UNSUPPORTED\n",
					__FUNCTION__, timer->name, timer->mode.kind);
			avr_timer_reconfigure(timer, 0);
			break;
	}
}

static void
avr_timer_write_ocr(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_timer_comp_p comp = param;
	unsigned update = comp == &comp->timer->comp[AVR_TIMER_COMPA] ? ASYNC_OCR_A : ASYNC_OCR_B;
	if (!avr_timer_async_defer(comp->timer, update, value))
		avr_timer_apply_write(comp->timer, avr_timer_apply_ocr, addr, value, param);
}

static void avr_timer_select_clock(avr_timer_t *p, uint8_t cs, uint8_t as2)
{
	p->ext_clock_flags &= ~(AVR_TIMER_EXTCLK_FLAG_TN | AVR_TIMER_EXTCLK_FLAG_EDGE |
		AVR_TIMER_EXTCLK_FLAG_AS2 | AVR_TIMER_EXTCLK_FLAG_STARTED);
	p->cs_div_value = 0;
	if (!cs)
		return;
	if (p->ext_clock_pin.reg && p->cs_div[cs] == AVR_TIMER_EXTCLK_CHOOSE) {
		p->cs_div_value = 1;
		p->ext_clock_flags |= AVR_TIMER_EXTCLK_FLAG_TN | (cs & AVR_TIMER_EXTCLK_FLAG_EDGE);
	} else {
		p->cs_div_value = 1 << p->cs_div[cs];
		if (as2)
			p->ext_clock_flags |= AVR_TIMER_EXTCLK_FLAG_AS2 | AVR_TIMER_EXTCLK_FLAG_EDGE;
	}
}

static void avr_timer_select_dual(avr_timer_t *p, avr_timer_wgm_t mode,
		uint8_t mode_changed, uint16_t counter, uint8_t cs, uint8_t as2)
{
	avr_t *avr = p->io.avr;
	avr_timer_cancel_all_cycle_timers(avr, p, 1);
	if (!p->dual.active) {
		p->dual.down = 0;
		p->dual.suppress_compare = 0;
		mode_changed = 1;
	}
	p->dual.active = 1;
	p->dual.anchor = avr->cycle;
	p->dual.counter = counter;
	p->mode = mode;
	p->wgm_op_mode_kind = mode.kind;
	p->wgm_op_mode_size = (1U << mode.size) - 1;
	if (mode_changed) {
		p->dual.pending_compare = 0;
		p->tov_top = mode.top == avr_timer_wgm_reg_icr ? _timer_get_icr(p) : p->wgm_op_mode_size;
		avr_timer_dual_transfer(p, avr->cycle);
		if (counter && counter == p->tov_top)
			p->dual.down = 1;
		else if (!counter)
			p->dual.down = 0;
	}
	for (unsigned channel = 0; channel < AVR_TIMER_COMP_COUNT; ++channel)
		avr_timer_update_compare_pin(p, channel);
	avr_timer_select_clock(p, cs, as2);
	avr_timer_dual_clock(p, 1);
}

static void
avr_timer_apply_control(
		struct avr_t * avr,
		avr_io_addr_t addr,
		uint8_t v,
		void * param)
{
	avr_timer_t * p = (avr_timer_t *)param;

	if (p->clock_gate)
		return;
	uint8_t as2 = avr_regbit_get(avr, p->as2);
	uint8_t cs = avr_regbit_get_array(avr, p->cs, ARRAY_SIZE(p->cs));
	uint8_t mode = avr_regbit_get_array(avr, p->wgm, ARRAY_SIZE(p->wgm));
	const uint16_t counter = (cs || p->dual.active) ?
		_avr_timer_get_current_tcnt(p) : _timer_get_tcnt(p);

	avr_core_watch_write(avr, addr, v);
	if (p->async_clock_pin.reg && addr == p->as2.reg) {
		if (v & ASYNC_EXCLK)
			p->ext_clock_flags &= ~AVR_TIMER_EXTCLK_FLAG_VIRT;
		else
			p->ext_clock_flags |= AVR_TIMER_EXTCLK_FLAG_VIRT;
	}

	uint8_t new_as2 = avr_regbit_get(avr, p->as2);
	uint8_t new_cs = avr_regbit_get_array(avr, p->cs, ARRAY_SIZE(p->cs));
	uint8_t new_mode = avr_regbit_get_array(avr, p->wgm, ARRAY_SIZE(p->wgm));
	const int changed = new_cs != cs || new_mode != mode || new_as2 != as2;
	if (avr_timer_dual_mode(p->wgm_op[new_mode].kind) && changed) {
		avr_timer_select_dual(p, p->wgm_op[new_mode], new_mode != mode, counter, new_cs, new_as2);
		return;
	}
	if (p->dual.active && !changed)
		avr_timer_dual_endpoints(p, avr->cycle);
	const int left_dual = p->dual.active && changed;
	if (left_dual) {
		p->dual.active = 0;
		avr->data[p->r_tcnt] = counter;
		if (p->r_tcnth)
			avr->data[p->r_tcnth] = counter >> 8;
	}
	for (int comp = 0; comp < AVR_TIMER_COMP_COUNT; ++comp)
		if (left_dual || p->comp[comp].com.reg == addr)
			avr_timer_update_compare_pin(p, comp);

	// only reconfigure the timer if "relevant" bits have changed
	// this prevent the timer reset when changing the edge detector
	// or other minor bits
	if (changed) {
	/* cs */
		if (new_cs == 0) {
			if (p->async_clock_pin.reg || p->atomic_16bit)
				avr->data[p->r_tcnt] = counter;
			if (p->atomic_16bit)
				avr->data[p->r_tcnth] = counter >> 8;
			p->cs_div_value = 0;		// reset prescaler
			// cancel everything
			avr_timer_cancel_all_cycle_timers(avr, p, 1);

			AVR_LOG(avr, LOG_TRACE, "TIMER: %s-%c clock turned off\n",
					__func__, p->name);
			return;
		}

		avr_timer_select_clock(p, new_cs, new_as2);

	/* mode */
		p->mode = p->wgm_op[new_mode];
		p->wgm_op_mode_kind = p->mode.kind;
		p->wgm_op_mode_size = (1 << p->mode.size) - 1;

		avr_timer_reconfigure(p, 1);
		if ((left_dual || p->async_clock_pin.reg || p->atomic_16bit) && counter)
			avr_timer_set_counter(p, counter);
	}
}

static int
avr_timer_async_pin_selected(avr_timer_t *p)
{
	return p->async_clock_pin.reg && avr_regbit_get(p->io.avr, p->as2) &&
		!(p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_VIRT);
}

static double
avr_timer_async_edge_at(avr_timer_t *p, uint32_t frequency)
{
	const avr_cycle_count_t elapsed = p->io.avr->cycle - p->async_anchor_cycle;
	return p->async_anchor_edge + (double)elapsed * p->ext_clock / frequency;
}

static void avr_timer_async_schedule(avr_timer_t *p);

static avr_cycle_count_t
avr_timer_async_update(avr_t *avr, avr_cycle_count_t when, void *param)
{
	avr_timer_t *p = param;
	avr_timer_async_commit(p, avr_timer_async_edge_at(p, avr->frequency) + 1e-9);
	avr_timer_async_schedule(p);
	return 0;
}

static void
avr_timer_async_schedule(avr_timer_t *p)
{
	avr_t *avr = p->io.avr;
	avr_cycle_timer_cancel(avr, avr_timer_async_update, p);
	if ((!p->ext_clock) || avr_timer_async_pin_selected(p))
		return;
	uint64_t next_edge = p->async_prescaler_reset_edge ? p->async_prescaler_reset_edge : UINT64_MAX;
	for (unsigned i = 0; i < ARRAY_SIZE(p->async_update_edge); ++i) {
		const uint64_t edge = p->async_update_edge[i];
		if (edge && edge < next_edge)
			next_edge = edge;
	}
	if (next_edge == UINT64_MAX)
		return;

	const double remaining = (next_edge - avr_timer_async_edge_at(p, avr->frequency)) *
		avr->frequency / p->ext_clock;
	const avr_cycle_count_t rounded = remaining > 0 ? remaining : 0;
	avr_cycle_timer_register(avr, rounded + (remaining > rounded), avr_timer_async_update, p);
}

static void
avr_timer_clear_prescaler(avr_timer_t *p)
{
	avr_t *avr = p->io.avr;
	p->async_prescaler = 0;
	if (p->dual.active) {
		const avr_cycle_count_t reference = p->clock_gate ? p->gated_at : avr->cycle;
		const uint32_t ticks = avr_timer_dual_elapsed(p, reference);
		p->dual.anchor = reference - ticks * p->dual.tick_cycles;
		avr_timer_dual_schedule(p);
		return;
	}
	if (!p->tov_cycles)
		return;

	const avr_cycle_count_t stride = ((double)p->tov_cycles + p->tov_cycles_fract) /
		(p->tov_top + 1) + .5;
	const avr_cycle_count_t reference = p->clock_gate ? p->gated_at : avr->cycle;
	const int64_t elapsed = reference - p->tov_base;
	if (stride <= 1 || elapsed <= 0)
		return;
	const avr_cycle_count_t shift = elapsed % stride;
	p->tov_base += shift;
	static const avr_cycle_timer_t callbacks[] = {
		avr_timer_tov, avr_timer_compa, avr_timer_compb, avr_timer_compc
	};
	for (unsigned i = 0; i < ARRAY_SIZE(callbacks); ++i) {
		const avr_cycle_count_t status = p->clock_gate ? p->gated_timer[i] :
			avr_cycle_timer_status(avr, callbacks[i], p);
		if (status && p->clock_gate)
			p->gated_timer[i] += shift;
		else if (status)
			avr_cycle_timer_register(avr, status - 1 + shift, callbacks[i], p);
	}
}

void
avr_timer_prescaler_reset(avr_timer_t *p)
{
	avr_t *avr = p->io.avr;
	if (p->async_prescaler_reset.reg && avr_regbit_get(avr, p->as2)) {
		const uint64_t edge = avr_timer_async_pin_selected(p) ? p->async_anchor_edge :
			avr_timer_async_edge_at(p, avr->frequency) + 1e-9;
		p->async_prescaler_reset_edge = edge + 1;
		avr_timer_async_schedule(p);
	} else {
		avr_timer_clear_prescaler(p);
	}
}

static int
avr_timer_async_defer(avr_timer_t *p, unsigned update, uint8_t value)
{
	avr_t *avr = p->io.avr;
	if (!p->async_clock_pin.reg || !avr_regbit_get(avr, p->as2))
		return 0;
	if (p->clock_gate & ~AVR_TIMER_GATE_SYNC)
		return 1;

	const uint64_t edge = avr_timer_async_pin_selected(p) ? p->async_anchor_edge :
		avr_timer_async_edge_at(p, avr->frequency) + 1e-9;
	p->async_update_edge[update] = edge + 2;
	p->async_update_value[update] = value;
	avr->data[p->as2.reg] |= 1 << update;
	avr_timer_async_schedule(p);
	return 1;
}

static void
avr_timer_async_commit(avr_timer_t *p, uint64_t edge)
{
	avr_t *avr = p->io.avr;
	if (p->async_prescaler_reset_edge && p->async_prescaler_reset_edge <= edge) {
		p->async_prescaler_reset_edge = 0;
		avr_timer_clear_prescaler(p);
		if (!(p->clock_gate & AVR_TIMER_GATE_SYNC))
			avr_regbit_clear(avr, p->async_prescaler_reset);
	}
	/* Compare/control registers transfer on the edge before its counter state is applied. */
	static const unsigned order[] = {ASYNC_OCR_A, ASYNC_OCR_B, ASYNC_TCCR_A, ASYNC_TCCR_B, ASYNC_TCNT};
	for (unsigned i = 0; i < ARRAY_SIZE(order); ++i) {
		const unsigned update = order[i];
		if (!p->async_update_edge[update] || p->async_update_edge[update] > edge)
			continue;
		p->async_update_edge[update] = 0;
		avr->data[p->as2.reg] &= ~(1 << update);
		const uint8_t value = p->async_update_value[update];
		if (update == ASYNC_TCNT) {
			avr_timer_apply_write(p, avr_timer_apply_tcnt, p->r_tcnt, value, p);
		} else if (update == ASYNC_OCR_A || update == ASYNC_OCR_B) {
			avr_timer_comp_p comp = &p->comp[update == ASYNC_OCR_A ? AVR_TIMER_COMPA : AVR_TIMER_COMPB];
			avr_timer_apply_write(p, avr_timer_apply_ocr, comp->r_ocr, value, comp);
		} else {
			const avr_io_addr_t addr = update == ASYNC_TCCR_A ? p->wgm[0].reg : p->cs[0].reg;
			avr_timer_apply_write(p, avr_timer_apply_control, addr, value, p);
		}
	}
}

static void
avr_timer_async_clear(avr_timer_t *p)
{
	avr_t *avr = p->io.avr;
	avr_cycle_timer_cancel(avr, avr_timer_async_update, p);
	for (unsigned i = 0; i < ARRAY_SIZE(p->async_update_edge); ++i)
		p->async_update_edge[i] = 0;
	avr->data[p->as2.reg] &= ~ASYNC_BUSY;
	p->async_anchor_cycle = avr->cycle;
	p->async_anchor_edge = 0;
	p->async_prescaler = 0;
	p->async_prescaler_reset_edge = 0;
	avr_regbit_clear(avr, p->async_prescaler_reset);
}

static uint8_t
avr_timer_async_read(avr_t *avr, avr_io_addr_t addr, void *param)
{
	avr_timer_t *p = param;
	/* Reads of the compare/control registers see their transfer latch. The
	 * counter read callback continues to report the active counter. */
	unsigned update = ASYNC_TCCR_A;
	if (addr == p->cs[0].reg)
		update = ASYNC_TCCR_B;
	else if (addr == p->comp[AVR_TIMER_COMPA].r_ocr)
		update = ASYNC_OCR_A;
	else if (addr == p->comp[AVR_TIMER_COMPB].r_ocr)
		update = ASYNC_OCR_B;
	if (p->async_update_edge[update])
		return p->async_update_value[update];
	return avr_core_watch_read(avr, addr);
}

static void
avr_timer_write(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *param)
{
	avr_timer_t *p = param;
	if (!p->async_clock_pin.reg) {
		avr_timer_apply_write(p, avr_timer_apply_control, addr, value, param);
		if (p->icnc.reg)
			avr_timer_refresh_capture(p);
		return;
	}
	if (addr == p->as2.reg) {
		if (p->clock_gate & ~AVR_TIMER_GATE_SYNC)
			return;
		const uint8_t current = avr->data[addr];
		const uint8_t select = p->as2.mask << p->as2.bit;
		const uint8_t exclk = (current & select ? current : value) & ASYNC_EXCLK;
		value = (value & select) | exclk | (current & ASYNC_BUSY);
		if ((current ^ value) & select) {
			avr_timer_async_clear(p);
			value &= ~ASYNC_BUSY;
			/* The previous clock mode remains in effect until apply_control captures TCNT2. */
			avr_timer_apply_write(p, avr_timer_apply_control, addr, value, param);
			return;
		}
		avr_timer_apply_write(p, avr_timer_apply_control, addr, value, param);
		return;
	}
	if (!avr_timer_async_defer(p, addr == p->cs[0].reg ? ASYNC_TCCR_B : ASYNC_TCCR_A, value))
		avr_timer_apply_write(p, avr_timer_apply_control, addr, value, param);
}

static int avr_timer_capture_active(const avr_timer_t *p)
{
	return !p->clock_gate && p->mode.top != avr_timer_wgm_reg_icr;
}

static void avr_timer_capture_edge(avr_timer_t *p, uint8_t before, uint8_t level,
		avr_cycle_count_t when)
{
	avr_t *avr = p->io.avr;
	if (before == level || level != avr_regbit_get(avr, p->ices) ||
			!avr_timer_capture_active(p))
		return;
	const uint16_t tcnt = avr_timer_tcnt_at(p, when);
	avr->data[p->r_icr] = tcnt;
	if (p->r_icrh)
		avr->data[p->r_icrh] = tcnt >> 8;
	avr_raise_interrupt(avr, &p->icr);
}

static avr_cycle_count_t avr_timer_capture_sample(avr_t *avr, avr_cycle_count_t when, void *param)
{
	(void)avr;
	avr_timer_t *p = param;
	const uint8_t before = p->capture_filtered;
	p->capture_filtered = p->capture_raw;
	avr_timer_capture_edge(p, before, p->capture_filtered, when);
	return 0;
}

static void avr_timer_refresh_capture(avr_timer_t *p)
{
	avr_t *avr = p->io.avr;
	const uint8_t level = avr_regbit_get(avr, p->acic) ? avr_regbit_get(avr, p->aco) : p->capture_pin;
	if (!avr_timer_capture_active(p) || !avr_regbit_get(avr, p->icnc)) {
		avr_cycle_timer_cancel(avr, avr_timer_capture_sample, p);
		p->capture_raw = level;
		avr_timer_capture_sample(avr, avr->cycle, p);
	} else if (level != p->capture_raw) {
		p->capture_raw = level;
		avr_cycle_timer_cancel(avr, avr_timer_capture_sample, p);
		// With no intervening transitions, the fourth clk_I/O sample
		// changes the filter output independent of Timer1's prescaler.
		if (level != p->capture_filtered)
			avr_cycle_timer_register(avr, 4, avr_timer_capture_sample, p);
	}
}

static void avr_timer_irq_icp(struct avr_irq_t *irq, uint32_t value, void *param)
{
	avr_timer_t *p = param;
	if (!p->icnc.reg) {
		avr_timer_capture_edge(p, !!irq->value, !!value, p->io.avr->cycle);
		return;
	}
	p->capture_pin = !!value;
	avr_timer_refresh_capture(p);
}

static void avr_timer_irq_aco(struct avr_irq_t *irq, uint32_t value, void *param)
{
	(void)irq;
	avr_timer_t *p = param;
	if (!p->icnc.reg) {
		avr_raise_irq(p->io.irq + TIMER_IRQ_IN_ICP, value);
		return;
	}
	avr_timer_refresh_capture(p);
}

static int
avr_timer_rescale_async_clock(avr_timer_t *p, const avr_timer_clock_scale_t *scale)
{
	const uint8_t mask = AVR_TIMER_EXTCLK_FLAG_AS2 | AVR_TIMER_EXTCLK_FLAG_VIRT;
	if (!scale || !scale->previous_divider || !scale->next_divider)
		return -1;
	avr_t *avr = p->io.avr;
	if (p->async_clock_pin.reg && avr_regbit_get(avr, p->as2) &&
			(p->ext_clock_flags & AVR_TIMER_EXTCLK_FLAG_VIRT)) {
		const uint32_t previous_frequency = (uint64_t)avr->frequency *
			scale->next_divider / scale->previous_divider;
		if (previous_frequency)
			p->async_anchor_edge = avr_timer_async_edge_at(p, previous_frequency);
		p->async_anchor_cycle = avr->cycle;
		avr_timer_async_schedule(p);
	}
	if (p->dual.active && (p->ext_clock_flags & mask) == mask) {
		avr_timer_dual_clock(p, (double)scale->previous_divider / scale->next_divider);
		return 0;
	}
	if ((p->ext_clock_flags & mask) != mask || !p->tov_cycles)
		return 0;

	static const avr_cycle_timer_t callbacks[] = {
		avr_timer_tov, avr_timer_compa, avr_timer_compb, avr_timer_compc
	};
	const uint64_t numerator = scale->previous_divider;
	const uint64_t denominator = scale->next_divider;
	/* Keep the TCNT phase and the pending overflow/compare events in
	 * oscillator time. A reconfigure would reuse the old CPU-cycle base. */
	const uint64_t reference = p->clock_gate ? p->gated_at : avr->cycle;
	const uint64_t elapsed = reference - p->tov_base;
	p->tov_base = reference - (elapsed * numerator / denominator);
	if (!p->tov_base)
		p->tov_base = 1;
	for (unsigned i = 0; i < ARRAY_SIZE(callbacks); ++i) {
		const avr_cycle_count_t pending = p->clock_gate ? p->gated_timer[i]
			: avr_cycle_timer_status(avr, callbacks[i], p);
		if (!pending)
			continue;
		const avr_cycle_count_t remaining = ((pending - 1) * numerator + denominator - 1) / denominator;
		if (p->clock_gate)
			p->gated_timer[i] = remaining + 1;
		else
			avr_cycle_timer_register(avr, remaining, callbacks[i], p);
	}

	double period = ((double)p->tov_cycles + p->tov_cycles_fract) * numerator / denominator;
	if (period < 1)
		period = 1;
	p->tov_cycles = (uint64_t)(period + .5);
	p->tov_cycles_fract = period - p->tov_cycles;
	p->phase_accumulator = 0;
	for (int i = 0; i < AVR_TIMER_COMP_COUNT; ++i) {
		if (p->comp[i].comp_cycles) {
			const uint32_t ocr = _timer_get_ocr(p, i);
			p->comp[i].comp_cycles = ocr == p->tov_top ? p->tov_cycles :
				(uint64_t)(period * (ocr + 1) / (p->tov_top + 1));
		}
	}
	return 0;
}

static int
avr_timer_ioctl(
		avr_io_t * port,
		uint32_t ctl,
		void * io_param)
{
	avr_timer_t * p = (avr_timer_t *)port;
	int res = -1;
	if (ctl == AVR_IOCTL_TIMER_SET_EDGE_OBSERVER(p->name)) {
		if (!io_param)
			return -1;
		p->edge_observer = *(const avr_timer_edge_observer_t *)io_param;
		return 0;
	}

	if (ctl == AVR_IOCTL_TIMER_RESCALE_CLOCK(p->name))
		return avr_timer_rescale_async_clock(p, io_param);

	if (ctl == AVR_IOCTL_TIMER_SET_TRACE(p->name)) {
		/* Allow setting individual trace flags */
		p->trace = *((uint32_t*)io_param);
		res = 0;
	} else if (ctl == AVR_IOCTL_TIMER_SET_FREQCLK(p->name)) {
		float new_freq = *((float*)io_param);
		if (new_freq >= 0.0f) {
			if (p->as2.reg) {
				if (new_freq <= port->avr->frequency/4) {
					p->ext_clock = new_freq;
					res = 0;
				}
			} else if (p->ext_clock_pin.reg) {
				if (new_freq <= port->avr->frequency/2) {
					p->ext_clock = new_freq;
					res = 0;
				}
			}
		}
	} else if (ctl == AVR_IOCTL_TIMER_SET_VIRTCLK(p->name)) {
		uint8_t new_val = *((uint8_t*)io_param);
		if (!new_val) {
			avr_ioport_getirq_t req_timer_clock_pin = {
				.bit = p->ext_clock_pin
			};
			if (avr_ioctl(p->io.avr, AVR_IOCTL_IOPORT_GETIRQ_REGBIT, &req_timer_clock_pin) > 0) {
				p->ext_clock_flags &= ~AVR_TIMER_EXTCLK_FLAG_VIRT;
				res = 0;
			}
		} else {
			p->ext_clock_flags |= AVR_TIMER_EXTCLK_FLAG_VIRT;
			res = 0;
		}
	}
	if (res >= 0)
		avr_timer_reconfigure(p, 0); // virtual clock: attempt to follow frequency change preserving the phase
	return res;
}

static void
avr_timer_reset(
		avr_io_t * port)
{
	avr_timer_t * p = (avr_timer_t *)port;
	avr_timer_cancel_all_cycle_timers(p->io.avr, p, 0);
	if (p->dual.active) {
		p->dual.active = 0;
		p->dual.counter = 0;
		for (unsigned channel = 0; channel < AVR_TIMER_COMP_COUNT; ++channel)
			p->dual.ocr[channel] = 0;
		p->mode = p->wgm_op[0];
		p->wgm_op_mode_kind = p->mode.kind;
		p->cs_div_value = 0;
		p->tov_top = 0;
		avr_timer_bind_clock_pin(p, 0);
	}
	p->clock_gate = 0;
	p->temp_high = 0;
	if (p->async_clock_pin.reg) {
		avr_timer_async_clear(p);
		p->ext_clock_flags |= AVR_TIMER_EXTCLK_FLAG_VIRT;
		p->cs_div_value = 0;
		p->tov_cycles = 0;
		p->tov_base = 0;
		avr_ioport_getirq_t req = {.bit = p->async_clock_pin};
		if (avr_ioctl(port->avr, AVR_IOCTL_IOPORT_GETIRQ_REGBIT, &req) > 0)
			avr_irq_register_notify(req.irq[0], avr_timer_irq_ext_clock, p);
	}

	// Each compare unit drives its own latch through the pin multiplexer.
	for (int compi = 0; compi < AVR_TIMER_COMP_COUNT; compi++) {
		avr_timer_comp_p channel = &p->comp[compi];
		channel->comp_cycles = 0;
		channel->output_level = 0;
		channel->output_pin = avr_ioport_getpin(port->avr, channel->com_pin);
		avr_timer_update_compare_pin(p, compi);
	}

	avr_irq_register_notify(port->irq + TIMER_IRQ_IN_ICP, avr_timer_irq_icp, p);
	avr_irq_register_notify(port->irq + TIMER_IRQ_IN_ACO, avr_timer_irq_aco, p);
	if (p->icnc.reg)
		avr_irq_register_notify(avr_iomem_getirq(port->avr, p->acic.reg, NULL, p->acic.bit),
			avr_timer_irq_aco, p);

	avr_ioport_getirq_t req = {
		.bit = p->icp
	};
	if (avr_ioctl(port->avr, AVR_IOCTL_IOPORT_GETIRQ_REGBIT, &req) > 0) {
		// cool, got an IRQ for the input capture pin
		//printf("%s-%c ICP Connecting PIN IRQ %d\n", __func__, p->name, req.irq[0]->irq);
		avr_connect_irq(req.irq[0], port->irq + TIMER_IRQ_IN_ICP);
		p->capture_pin = p->capture_raw = p->capture_filtered = !!req.irq[0]->value;
	}
	p->ext_clock_flags &= ~(AVR_TIMER_EXTCLK_FLAG_STARTED | AVR_TIMER_EXTCLK_FLAG_TN |
							AVR_TIMER_EXTCLK_FLAG_AS2 | AVR_TIMER_EXTCLK_FLAG_REVDIR);

}

static const char * irq_names[TIMER_IRQ_COUNT] = {
	[TIMER_IRQ_OUT_PWM0] = "8>pwm0",
	[TIMER_IRQ_OUT_PWM1] = "8>pwm1",
	[TIMER_IRQ_OUT_PWM2] = "8>pwm2",
	[TIMER_IRQ_IN_ICP] = "<icp",
	[TIMER_IRQ_IN_ACO] = "<aco",
	[TIMER_IRQ_OUT_COMP + 0] = ">compa",
	[TIMER_IRQ_OUT_COMP + 1] = ">compb",
	[TIMER_IRQ_OUT_COMP + 2] = ">compc",
};

static	avr_io_t	_io = {
	.kind = "timer",
	.irq_names = irq_names,
	.reset = avr_timer_reset,
	.ioctl = avr_timer_ioctl,
};

void
avr_timer_init(
		avr_t * avr,
		avr_timer_t * p)
{
	p->io = _io;

	avr_register_io(avr, &p->io);
	avr_register_vector(avr, &p->overflow);
	avr_register_vector(avr, &p->icr);
	avr_register_interrupt_flags(avr, p->overflow.raised.reg);
	avr_register_interrupt_flags(avr, p->icr.raised.reg);

	// allocate this module's IRQ
	avr_io_setirqs(&p->io, AVR_IOCTL_TIMER_GETIRQ(p->name), TIMER_IRQ_COUNT, NULL);

	// marking IRQs as "filtered" means they don't propagate if the
	// new value raised is the same as the last one.. in the case of the
	// pwm value it makes sense not to bother.
	p->io.irq[TIMER_IRQ_OUT_PWM0].flags |= IRQ_FLAG_FILTERED;
	p->io.irq[TIMER_IRQ_OUT_PWM1].flags |= IRQ_FLAG_FILTERED;
	p->io.irq[TIMER_IRQ_OUT_PWM2].flags |= IRQ_FLAG_FILTERED;

	if (p->wgm[0].reg) // these are not present on older AVRs
		avr_register_io_write(avr, p->wgm[0].reg, avr_timer_write, p);
	if (p->wgm[1].reg &&
			(p->wgm[1].reg != p->wgm[0].reg))
		avr_register_io_write(avr, p->wgm[1].reg, avr_timer_write, p);
	if (p->wgm[2].reg &&
			(p->wgm[2].reg != p->wgm[0].reg) &&
			(p->wgm[2].reg != p->wgm[1].reg))
		avr_register_io_write(avr, p->wgm[2].reg, avr_timer_write, p);
	if (p->wgm[3].reg &&
			(p->wgm[3].reg != p->wgm[0].reg) &&
			(p->wgm[3].reg != p->wgm[1].reg) &&
			(p->wgm[3].reg != p->wgm[2].reg))
		avr_register_io_write(avr, p->wgm[3].reg, avr_timer_write, p);

	avr_register_io_write(avr, p->cs[0].reg, avr_timer_write, p);
	if (p->cs[1].reg &&
			(p->cs[1].reg != p->cs[0].reg))
		avr_register_io_write(avr, p->cs[1].reg, avr_timer_write, p);
	if (p->cs[2].reg &&
			(p->cs[2].reg != p->cs[0].reg) && (p->cs[2].reg != p->cs[1].reg))
		avr_register_io_write(avr, p->cs[2].reg, avr_timer_write, p);
	if (p->cs[3].reg &&
			(p->cs[3].reg != p->cs[0].reg) &&
			(p->cs[3].reg != p->cs[1].reg) &&
			(p->cs[3].reg != p->cs[2].reg))
		avr_register_io_write(avr, p->cs[3].reg, avr_timer_write, p);

	if (p->as2.reg) // as2 signifies timer/counter 2... therefore must check for register.
		avr_register_io_write(avr, p->as2.reg, avr_timer_write, p);

	/*
	 * Even if the timer is 16 bits, we don't care to have watches on the
	 * high bytes because the datasheet says that the low address is always
	 * the trigger.
	 */
	for (int compi = 0; compi < AVR_TIMER_COMP_COUNT; compi++) {
		p->comp[compi].timer = p;

		avr_register_vector(avr, &p->comp[compi].interrupt);
		avr_register_interrupt_flags(avr, p->comp[compi].interrupt.raised.reg);
		if (p->comp[compi].com.reg)
			avr_register_io_write(avr, p->comp[compi].com.reg, avr_timer_write, p);

		if (p->comp[compi].r_ocr) // not all timers have all comparators
			avr_register_io_write(avr, p->comp[compi].r_ocr, avr_timer_write_ocr, &p->comp[compi]);
		if (p->atomic_16bit && p->comp[compi].r_ocrh)
			avr_register_io_write(avr, p->comp[compi].r_ocrh, avr_timer_high_write, p);
	}
	avr_register_io_write(avr, p->r_tcnt, avr_timer_tcnt_write, p);
	avr_register_io_read(avr, p->r_tcnt, avr_timer_tcnt_read, p);
	if (p->r_icr)
		avr_register_io_write(avr, p->r_icr, avr_timer_write_icr, p);
	if (p->atomic_16bit) {
		avr_register_io_write(avr, p->r_tcnth, avr_timer_high_write, p);
		avr_register_io_read(avr, p->r_tcnth, avr_timer_high_read, p);
		avr_register_io_write(avr, p->r_icrh, avr_timer_high_write, p);
		avr_register_io_read(avr, p->r_icrh, avr_timer_high_read, p);
		avr_register_io_read(avr, p->r_icr, avr_timer_icr_read, p);
	}

	if (p->async_clock_pin.reg) {
		avr_register_io_read(avr, p->wgm[0].reg, avr_timer_async_read, p);
		avr_register_io_read(avr, p->cs[0].reg, avr_timer_async_read, p);
		avr_register_io_read(avr, p->comp[AVR_TIMER_COMPA].r_ocr, avr_timer_async_read, p);
		avr_register_io_read(avr, p->comp[AVR_TIMER_COMPB].r_ocr, avr_timer_async_read, p);
	}

	if (p->as2.reg) {
		p->ext_clock_flags = AVR_TIMER_EXTCLK_FLAG_VIRT;
		p->ext_clock = 32768.0f;
	} else {
		p->ext_clock_flags = 0;
		p->ext_clock = 0.0f;
	}
}
