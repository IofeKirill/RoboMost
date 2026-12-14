/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stddef.h>
#include "avr_usart.h"
#include "sim_core.h"

DEFINE_FIFO(uint16_t, uart_fifo);

enum {
	USART_ASYNC = 0, USART_SYNC = 1, USART_MSPIM = 3,
	USART_RX_NINTH = 1 << 8, USART_RX_FRAME_ERROR = 1 << 9,
	USART_RX_PARITY_ERROR = 1 << 10, USART_RX_OVERRUN = 1 << 11
};

static unsigned usart_mode(const avr_usart_t *p)
{
	return p->uart.io.avr->data[p->uart.r_ucsrc] >> 6;
}

static uint8_t usart_clock_polarity(const avr_usart_t *p)
{
	return p->uart.io.avr->data[p->uart.r_ucsrc] & 1;
}

static uint8_t usart_clock_master(const avr_usart_t *p)
{
	return usart_mode(p) == USART_MSPIM ||
		(usart_mode(p) == USART_SYNC &&
		 (p->uart.io.avr->data[p->xck.port->r_ddr] & p->xck.mask));
}

static avr_usart_frame_t usart_format(avr_usart_t *p)
{
	static const uint8_t sizes[] = {5, 6, 7, 8, 8, 8, 8, 9};
	avr_t *avr = p->uart.io.avr;
	const uint8_t control = avr->data[p->uart.r_ucsrc];
	if (usart_mode(p) == USART_MSPIM)
		return (avr_usart_frame_t){8, 0, 0, !!(control & 4)};
	const uint8_t parity = (control >> 4) & 3;
	return (avr_usart_frame_t){
		sizes[avr_regbit_get(avr, p->uart.ucsz) |
			(avr_regbit_get(avr, p->uart.ucsz2) << 2)],
		parity >= 2 ? parity : 0, 1 + avr_regbit_get(avr, p->uart.usbs), 1
	};
}

static avr_cycle_count_t usart_divisor(avr_usart_t *p)
{
	avr_t *avr = p->uart.io.avr;
	return 1 + avr_regbit_get(avr, p->uart.ubrrl) +
		(avr_regbit_get(avr, p->uart.ubrrh) << 8);
}

static uint8_t usart_parity(uint16_t word, avr_usart_frame_t format)
{
	uint8_t bit = format.parity == 3;
	for (uint8_t index = 0; index < format.size; ++index)
		bit ^= (word >> index) & 1;
	return bit;
}

static void usart_clear_flag(avr_t *avr, avr_int_vector_t *vector)
{
	avr_clear_interrupt(avr, vector);
	avr_regbit_clear(avr, vector->raised);
}

static uint8_t usart_tx_enabled(avr_usart_t *p)
{
	return avr_regbit_get(p->uart.io.avr, p->uart.txen) || p->tx_draining;
}

static void usart_drive(avr_usart_t *p)
{
	avr_t *avr = p->uart.io.avr;
	const uint8_t valid_mode = usart_mode(p) != 2;
	/* PRUSART stops the clock and leaves the configured pin mux occupied. */
	const uint8_t tx = valid_mode && usart_tx_enabled(p);
	const uint8_t rx = valid_mode && avr_regbit_get(avr, p->uart.rxen);
	const uint8_t clock = usart_mode(p) != USART_ASYNC && (tx || rx);
	avr_ioport_override(p->rx, AVR_IOPORT_OVERRIDE_USART, rx, 0, AVR_IOPORT_DIRECTION_INPUT);
	avr_ioport_override(p->tx, AVR_IOPORT_OVERRIDE_USART, tx, p->tx_level,
			AVR_IOPORT_DIRECTION_OUTPUT);
	/* DDR_XCK is the synchronous mode selector; keep the PORT latch separate. */
	avr_ioport_override(p->xck, AVR_IOPORT_OVERRIDE_USART, clock, p->clock_level,
			AVR_IOPORT_DIRECTION_LATCH);
}

static void usart_observe(avr_usart_t *p, avr_cycle_count_t when, uint8_t sample)
{
	if (p->observer.notify)
		p->observer.notify(p->observer.context, when, sample);
}

static void usart_status_from_fifo(avr_usart_t *p)
{
	avr_uart_t *uart = &p->uart;
	avr_t *avr = uart->io.avr;
	const uint16_t word = p->rx_count ? p->rx_buffer[0] : 0;
	avr_regbit_setto(avr, uart->fe, !!(word & USART_RX_FRAME_ERROR));
	avr_regbit_setto(avr, uart->upe, !!(word & USART_RX_PARITY_ERROR));
	avr_regbit_setto(avr, uart->dor, !!(word & USART_RX_OVERRUN));
	avr_regbit_setto(avr, uart->rxb8, !!(word & USART_RX_NINTH));
	if (p->rx_count)
		avr_raise_interrupt(avr, &uart->rxc);
	else
		usart_clear_flag(avr, &uart->rxc);
}

static void usart_receive_word(avr_usart_t *p, uint16_t word)
{
	if (p->rx_overrun) {
		word |= USART_RX_OVERRUN;
		p->rx_overrun = 0;
	}
	if (p->rx_count == 2) {
		p->rx_shift_waiting = 1;
		p->rx_shift = word;
	} else {
		p->rx_buffer[p->rx_count++] = word;
		usart_status_from_fifo(p);
	}
}

static void usart_begin_receive(avr_usart_t *p)
{
	p->rx_active = 1;
	p->rx_index = 0;
	p->rx_word = 0;
	p->rx_format = usart_format(p);
}

static void usart_overrun_on_start(avr_usart_t *p)
{
	if (p->rx_shift_waiting) {
		p->rx_shift_waiting = 0;
		p->rx_overrun = 1;
	}
}

static void usart_receive_bit(avr_usart_t *p, uint8_t bit)
{
	const uint8_t index = p->rx_index++;
	const avr_usart_frame_t frame = p->rx_format;
	if (index == 0) {
		/* A short negative spike does not qualify as a start bit. */
		if (bit)
			p->rx_active = 0;
		else
			usart_overrun_on_start(p);
		return;
	}
	if (index <= frame.size) {
		p->rx_word |= (uint16_t)bit << (index - 1);
		return;
	}
	if (frame.parity && index == frame.size + 1) {
		if (bit != usart_parity(p->rx_word, frame))
			p->rx_word |= USART_RX_PARITY_ERROR;
		return;
	}

	/* Receiver checks the first stop bit only, even when USBS is set. */
	p->rx_active = 0;
	if (!bit)
		p->rx_word |= USART_RX_FRAME_ERROR;
	const int mpcm = p->uart.io.avr->data[p->uart.r_ucsra] & 1;
	if (!mpcm || (frame.size == 9 ? p->rx_word & USART_RX_NINTH : bit))
		usart_receive_word(p, p->rx_word);
}

static avr_cycle_count_t usart_async_sample(avr_t *avr, avr_cycle_count_t when, void *arg)
{
	(void)avr;
	avr_usart_t *p = arg;
	usart_observe(p, when, 1);
	p->rx_ones += avr_ioport_level(p->rx);
	if (++p->rx_samples != 3)
		return when + p->rx_sample_cycles;
	usart_receive_bit(p, p->rx_ones >= 2);
	p->rx_samples = p->rx_ones = 0;
	return p->rx_active ? when + p->rx_bit_cycles - 2 * p->rx_sample_cycles : 0;
}

static void usart_rx_changed(avr_irq_t *irq, uint32_t value, void *arg)
{
	(void)irq;
	avr_usart_t *p = arg;
	const uint8_t falling = p->last_rx && !value;
	p->last_rx = !!value;
	avr_t *avr = p->uart.io.avr;
	if (!falling || p->rx_active || p->clock_gated || usart_mode(p) != USART_ASYNC ||
			!avr_regbit_get(avr, p->uart.rxen))
		return;
	usart_begin_receive(p);
	p->rx_samples = p->rx_ones = 0;
	p->rx_sample_cycles = usart_divisor(p);
	p->rx_bit_cycles = p->rx_sample_cycles * (avr_regbit_get(avr, p->uart.u2x) ? 8 : 16);
	avr_cycle_timer_register(avr, p->rx_bit_cycles / 2 - p->rx_sample_cycles,
			usart_async_sample, p);
}

static void usart_sync_receive(avr_usart_t *p)
{
	if (!avr_regbit_get(p->uart.io.avr, p->uart.rxen))
		return;
	const uint8_t bit = avr_ioport_level(p->rx);
	if (usart_mode(p) == USART_MSPIM) {
		const avr_usart_frame_t frame = usart_format(p);
		const uint8_t index = p->rx_sync_byte_bits++;
		if (index == 0)
			usart_overrun_on_start(p);
		p->rx_word |= (uint16_t)bit << (frame.lsb_first ? index : 7 - index);
		if (p->rx_sync_byte_bits == 8) {
			usart_receive_word(p, p->rx_word);
			p->rx_word = p->rx_sync_byte_bits = 0;
		}
	} else if (p->rx_active || !bit) {
		if (!p->rx_active)
			usart_begin_receive(p);
		usart_receive_bit(p, bit);
	}
}

static void usart_load_shifter(avr_usart_t *p)
{
	avr_t *avr = p->uart.io.avr;
	const avr_usart_frame_t frame = usart_format(p);
	const uint8_t framed = usart_mode(p) != USART_MSPIM;
	uint8_t length = framed;
	uint16_t symbols = 0;
	uint16_t data = p->tx_data & ((1U << frame.size) - 1);
	for (uint8_t index = 0; index < frame.size; ++index)
		symbols |= ((data >> (frame.lsb_first ? index : frame.size - 1 - index)) & 1) << length++;
	if (frame.parity)
		symbols |= usart_parity(data, frame) << length++;
	for (uint8_t stop = 0; stop < frame.stops; ++stop)
		symbols |= 1U << length++;
	p->tx_symbols = symbols;
	p->tx_length = length;
	p->tx_index = p->tx_phase = p->tx_holding = 0;
	p->tx_value = data;
	p->tx_active = 1;
	const avr_cycle_count_t divisor = usart_divisor(p);
	p->tx_bit_cycles = divisor * (usart_mode(p) == USART_ASYNC ?
		(avr_regbit_get(avr, p->uart.u2x) ? 8 : 16) : 1);
	avr_raise_interrupt(avr, &p->uart.udrc);
}

static void usart_transmit_complete(avr_usart_t *p)
{
	p->tx_active = 0;
	if (!p->tx_holding) {
		p->tx_draining = 0;
		avr_raise_interrupt(p->uart.io.avr, &p->uart.txc);
	}
	avr_raise_irq(p->uart.io.irq + UART_IRQ_OUTPUT, p->tx_value);
}

static void usart_set_tx_symbol(avr_usart_t *p)
{
	p->tx_level = (p->tx_symbols >> p->tx_index++) & 1;
}

static avr_cycle_count_t usart_tx_tick(avr_t *avr, avr_cycle_count_t when, void *arg)
{
	(void)avr;
	avr_usart_t *p = arg;
	if (p->clock_gated || !usart_tx_enabled(p))
		return 0;
	const unsigned mode = usart_mode(p);
	if (mode == USART_ASYNC) {
		if (p->tx_active && p->tx_index == p->tx_length)
			usart_transmit_complete(p);
		if (!p->tx_active && p->tx_holding && usart_tx_enabled(p))
			usart_load_shifter(p);
		if (p->tx_active)
			usart_set_tx_symbol(p);
		else
			p->tx_level = 1;
		usart_drive(p);
		usart_observe(p, when, 0);
		return p->tx_active ? when + p->tx_bit_cycles : 0;
	}

	if (!p->tx_active) {
		if (!p->tx_holding || !usart_clock_master(p))
			return 0;
		usart_load_shifter(p);
		/* SPI phase zero presents the first data bit before the leading edge. */
		if (mode == USART_MSPIM && !(p->uart.io.avr->data[p->uart.r_ucsrc] & 2)) {
			usart_set_tx_symbol(p);
			usart_drive(p);
			usart_observe(p, when, 0);
			return when + p->tx_bit_cycles;
		}
	}

	const uint8_t polarity = usart_clock_polarity(p);
	const uint8_t leading = p->clock_level == polarity;
	const uint8_t sample_leading = mode == USART_MSPIM &&
		!(p->uart.io.avr->data[p->uart.r_ucsrc] & 2);
	p->clock_level = !p->clock_level;
	if (leading != sample_leading && p->tx_index < p->tx_length)
		usart_set_tx_symbol(p);
	usart_drive(p);
	usart_observe(p, when, leading == sample_leading);
	if (leading == sample_leading) {
		usart_sync_receive(p);
		++p->tx_phase;
	}

	if (!leading && p->tx_phase == p->tx_length) {
		usart_transmit_complete(p);
		if (p->tx_holding && sample_leading) {
			/* The final trailing edge can stage the following byte. */
			usart_load_shifter(p);
			usart_set_tx_symbol(p);
		}
		usart_drive(p);
		usart_observe(p, when, 0);
		if (!p->tx_active && !p->tx_holding)
			return 0;
	}
	return when + p->tx_bit_cycles;
}

static avr_cycle_count_t usart_sample_xck(avr_t *avr, avr_cycle_count_t when, void *arg)
{
	avr_usart_t *p = arg;
	const uint8_t level = p->last_xck;
	const uint8_t changed = p->sampled_xck != level;
	p->sampled_xck = level;
	if (!changed || p->clock_gated || usart_mode(p) != USART_SYNC || usart_clock_master(p))
		return 0;
	if (level == usart_clock_polarity(p)) {
		usart_observe(p, when, avr_regbit_get(avr, p->uart.rxen));
		usart_sync_receive(p);
		if (p->tx_active && p->tx_index == p->tx_length)
			usart_transmit_complete(p);
	} else if (usart_tx_enabled(p)) {
		if (!p->tx_active && p->tx_holding)
			usart_load_shifter(p);
		if (p->tx_active)
			usart_set_tx_symbol(p);
		else
			p->tx_level = 1;
	}
	usart_drive(p);
	usart_observe(p, when, 0);
	return 0;
}

static void usart_xck_changed(avr_irq_t *irq, uint32_t value, void *arg)
{
	(void)irq;
	avr_usart_t *p = arg;
	if (p->last_xck == !!value)
		return;
	p->last_xck = !!value;
	if (p->clock_gated || usart_mode(p) != USART_SYNC || usart_clock_master(p)) {
		p->sampled_xck = p->last_xck;
		return;
	}
	/* The slave clock input passes through a two-cycle synchronizer. */
	avr_cycle_timer_register(p->uart.io.avr, 2, usart_sample_xck, p);
}

/* The serial monitor still offers characters through the host byte IRQ. Pace
 * the separate monitor queue in CPU cycles and let the peripheral own RXC. */
static avr_cycle_count_t usart_monitor_period(avr_usart_t *p)
{
	const avr_usart_frame_t frame = usart_format(p);
	avr_t *avr = p->uart.io.avr;
	const avr_cycle_count_t bit = usart_divisor(p) * (usart_mode(p) == USART_ASYNC ?
		(avr_regbit_get(avr, p->uart.u2x) ? 8 : 16) : 2);
	return bit * (usart_mode(p) == USART_MSPIM ? 8 :
		1 + frame.size + !!frame.parity + frame.stops);
}

static avr_cycle_count_t usart_monitor_receive(avr_t *avr, avr_cycle_count_t when, void *arg)
{
	avr_usart_t *p = arg;
	if (p->clock_gated || !avr_regbit_get(avr, p->uart.rxen) ||
			p->rx_count == 2 || uart_fifo_isempty(&p->uart.input))
		return 0;
	const uint16_t input = uart_fifo_read(&p->uart.input);
	uint16_t frame = input & 0x1ff;
	if (input & UART_INPUT_FE)
		frame |= USART_RX_FRAME_ERROR;
	usart_receive_word(p, frame);
	avr_raise_irq(p->uart.io.irq + UART_IRQ_OUT_XOFF, 0);
	avr_raise_irq(p->uart.io.irq + UART_IRQ_OUT_XON, 1);
	return p->rx_count < 2 && !uart_fifo_isempty(&p->uart.input) ?
		when + usart_monitor_period(p) : 0;
}

static void usart_kick_monitor(avr_usart_t *p)
{
	avr_t *avr = p->uart.io.avr;
	if (!p->clock_gated && p->rx_count < 2 && !uart_fifo_isempty(&p->uart.input) &&
			!avr_cycle_timer_status(avr, usart_monitor_receive, p))
		avr_cycle_timer_register(avr, usart_monitor_period(p), usart_monitor_receive, p);
}

static void usart_monitor_input(avr_irq_t *irq, uint32_t value, void *arg)
{
	(void)irq;
	avr_usart_t *p = arg;
	if (!avr_regbit_get(p->uart.io.avr, p->uart.rxen) || uart_fifo_isfull(&p->uart.input))
		return;
	uart_fifo_write(&p->uart.input, value);
	if (uart_fifo_isfull(&p->uart.input))
		avr_raise_irq(p->uart.io.irq + UART_IRQ_OUT_XOFF, 1);
	/* A reentrant enqueue from the pump is covered by the monitor callback's
	 * next deadline. Starting a duplicate timer here would repeat a byte. */
	if (p->rx_count != 0)
		return;
	usart_kick_monitor(p);
}

static uint8_t usart_read_data(avr_t *avr, avr_io_addr_t addr, void *arg)
{
	avr_usart_t *p = arg;
	avr->data[addr] = 0;
	if (p->rx_count && !p->power_gated) {
		avr->data[addr] = p->rx_buffer[0] & 0xff;
		p->rx_buffer[0] = p->rx_buffer[1];
		--p->rx_count;
		if (p->rx_shift_waiting) {
			p->rx_buffer[p->rx_count++] = p->rx_shift;
			p->rx_shift_waiting = 0;
		}
		usart_status_from_fifo(p);
		usart_kick_monitor(p);
	}
	return avr_core_watch_read(avr, addr);
}

static void usart_kick_transmitter(avr_usart_t *p)
{
	avr_t *avr = p->uart.io.avr;
	if (!p->clock_gated && p->tx_holding && usart_tx_enabled(p) &&
			(usart_mode(p) == USART_ASYNC || usart_clock_master(p)) &&
			!avr_cycle_timer_status(avr, usart_tx_tick, p))
		avr_cycle_timer_register(avr, 1, usart_tx_tick, p);
}

static void usart_write_data(avr_t *avr, avr_io_addr_t addr, uint8_t data, void *arg)
{
	(void)addr;
	avr_usart_t *p = arg;
	if (p->clock_gated || p->tx_holding || usart_mode(p) == 2)
		return;
	p->tx_data = data | ((avr->data[p->uart.r_ucsrb] & 1) << 8);
	p->tx_holding = 1;
	usart_clear_flag(avr, &p->uart.udrc);
	usart_kick_transmitter(p);
}

static void usart_flush_receiver(avr_usart_t *p)
{
	avr_t *avr = p->uart.io.avr;
	avr_cycle_timer_cancel(avr, usart_async_sample, p);
	avr_cycle_timer_cancel(avr, usart_monitor_receive, p);
	p->rx_active = p->rx_count = p->rx_shift_waiting = p->rx_overrun = 0;
	p->rx_word = p->rx_sync_byte_bits = 0;
	p->paused_rx = p->paused_monitor = 0;
	uart_fifo_reset(&p->uart.input);
	usart_status_from_fifo(p);
	avr_raise_irq(p->uart.io.irq + UART_IRQ_OUT_XOFF, 1);
}

static void usart_control_write(avr_t *avr, avr_io_addr_t addr, uint8_t value, void *arg)
{
	avr_usart_t *p = arg;
	avr_uart_t *uart = &p->uart;
	if (p->power_gated)
		return;
	if (addr == uart->r_ucsra) {
		avr_core_watch_write(avr, addr, (avr->data[addr] & 0xfc) | (value & 3));
		if (value & 0x40)
			usart_clear_flag(avr, &uart->txc);
	} else if (addr == uart->r_ucsrb) {
		const uint8_t old = avr->data[addr];
		avr_core_watch_write(avr, addr, (old & 2) | (value & 0xfd));
		if ((old & 8) && !(value & 8))
			p->tx_draining = p->tx_active || p->tx_holding;
		if ((old ^ value) & 0x10) {
			if (!(value & 0x10)) {
				usart_flush_receiver(p);
			} else {
				avr_raise_irq(uart->io.irq + UART_IRQ_OUT_XOFF, 0);
				avr_raise_irq(uart->io.irq + UART_IRQ_OUT_XON, 1);
			}
		}
		if (avr_regbit_get(avr, uart->udrc.raised))
			avr_raise_interrupt(avr, &uart->udrc);
		if (avr_regbit_get(avr, uart->txc.raised))
			avr_raise_interrupt(avr, &uart->txc);
		usart_status_from_fifo(p);
	} else if (addr == uart->r_ucsrc) {
		avr_core_watch_write(avr, addr, value);
		if (!p->tx_active)
			p->clock_level = usart_clock_polarity(p);
	} else {
		avr_core_watch_write(avr, addr, addr == uart->ubrrh.reg ? value & 0x0f : value);
	}
	usart_drive(p);
	usart_kick_transmitter(p);
}

static void usart_level_interrupt_return(avr_irq_t *irq, uint32_t value, void *arg)
{
	if (value)
		return;
	avr_usart_t *p = arg;
	avr_t *avr = p->uart.io.avr;
	avr_int_vector_t *vector = irq == p->uart.rxc.irq + AVR_INT_IRQ_RUNNING ?
		&p->uart.rxc : &p->uart.udrc;
	if (avr_regbit_get(avr, vector->raised))
		avr_raise_interrupt(avr, vector);
}

void avr_usart_clock_gate(avr_usart_t *p, uint8_t power, uint8_t sleep)
{
	avr_t *avr = p->uart.io.avr;
	const uint8_t gated = !!(power || sleep);
	p->power_gated = !!power;
	p->sleep_gated = !!sleep;
	struct {
		avr_cycle_timer_t timer;
		avr_cycle_count_t *remaining;
	} clocks[] = {
		{usart_tx_tick, &p->paused_tx}, {usart_async_sample, &p->paused_rx},
		{usart_monitor_receive, &p->paused_monitor}
	};
	if (gated != p->clock_gated) {
		p->clock_gated = gated;
		if (gated) {
			avr_cycle_timer_cancel(avr, usart_sample_xck, p);
			p->sampled_xck = p->last_xck;
		}
		for (unsigned i = 0; i < ARRAY_SIZE(clocks); ++i) {
			if (gated) {
				*clocks[i].remaining = avr_cycle_timer_status(avr, clocks[i].timer, p);
				avr_cycle_timer_cancel(avr, clocks[i].timer, p);
			} else if (*clocks[i].remaining) {
				const avr_cycle_count_t left = *clocks[i].remaining - 1;
				avr_cycle_timer_register(avr, left ? left : 1, clocks[i].timer, p);
				*clocks[i].remaining = 0;
			}
		}
		if (!gated) {
			usart_kick_monitor(p);
			usart_kick_transmitter(p);
		}
	}
	usart_drive(p);
}

static void usart_reset(avr_io_t *io)
{
	avr_usart_t *p = (avr_usart_t *)io;
	avr_t *avr = io->avr;
	avr_cycle_timer_cancel(avr, usart_tx_tick, p);
	avr_cycle_timer_cancel(avr, usart_sample_xck, p);
	p->clock_gated = p->power_gated = p->sleep_gated = 0;
	p->tx_holding = p->tx_active = p->tx_draining = p->clock_level = 0;
	p->tx_level = 1;
	p->last_rx = avr_ioport_level(p->rx);
	p->last_xck = p->sampled_xck = avr_ioport_level(p->xck);
	p->paused_tx = 0;
	usart_flush_receiver(p);
	avr->data[p->uart.r_ucsra] = 0x20;
	avr->data[p->uart.r_ucsrb] = 0;
	avr->data[p->uart.r_ucsrc] = 6;
	usart_drive(p);
}

static int usart_ioctl(avr_io_t *io, uint32_t call, void *argument)
{
	avr_usart_t *p = (avr_usart_t *)io;
	if (!argument)
		return -1;
	if (call == AVR_IOCTL_USART_SET_EDGE_OBSERVER(0))
		p->observer = *(const avr_usart_edge_observer_t *)argument;
	else if (call == AVR_IOCTL_UART_SET_FLAGS(p->uart.name))
		p->uart.flags = *(const uint32_t *)argument;
	else if (call == AVR_IOCTL_UART_GET_FLAGS(p->uart.name))
		*(uint32_t *)argument = p->uart.flags;
	else
		return -1;
	return 0;
}

void avr_usart_init(avr_t *avr, avr_usart_t *p)
{
	static const char *names[] = {"16<in", "9>out", ">xon", ">xoff"};
	avr_uart_t *uart = &p->uart;
	uart->io = (avr_io_t){.kind = "uart", .reset = usart_reset, .ioctl = usart_ioctl,
		.irq_names = names};
	avr_register_io(avr, &uart->io);
	avr_register_vector(avr, &uart->rxc);
	avr_register_vector(avr, &uart->txc);
	avr_register_vector(avr, &uart->udrc);
	avr_io_setirqs(&uart->io, AVR_IOCTL_UART_GETIRQ(uart->name), UART_IRQ_COUNT, NULL);
	uart->io.irq[UART_IRQ_OUT_XOFF].flags |= IRQ_FLAG_FILTERED;
	p->rx = avr_ioport_get_named_pin(avr, 'D', 0);
	p->tx = avr_ioport_get_named_pin(avr, 'D', 1);
	p->xck = avr_ioport_get_named_pin(avr, 'D', 4);
	avr_irq_register_notify(p->rx.port->io.irq + 0, usart_rx_changed, p);
	avr_irq_register_notify(p->xck.port->io.irq + 4, usart_xck_changed, p);
	avr_irq_register_notify(uart->io.irq + UART_IRQ_INPUT, usart_monitor_input, p);
	avr_irq_register_notify(uart->udrc.irq + AVR_INT_IRQ_RUNNING, usart_level_interrupt_return, p);
	avr_irq_register_notify(uart->rxc.irq + AVR_INT_IRQ_RUNNING, usart_level_interrupt_return, p);
	avr_register_io_read(avr, uart->r_udr, usart_read_data, p);
	avr_register_io_write(avr, uart->r_udr, usart_write_data, p);
	const avr_io_addr_t control[] = {uart->r_ucsra, uart->r_ucsrb, uart->r_ucsrc,
		uart->ubrrl.reg, uart->ubrrh.reg};
	for (unsigned i = 0; i < ARRAY_SIZE(control); ++i)
		avr_register_io_write(avr, control[i], usart_control_write, p);
}
