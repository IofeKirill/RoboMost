/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ROBO_SIMAVR_USART_H
#define ROBO_SIMAVR_USART_H

#include "avr_uart.h"
#include "avr_ioport.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AVR_IOCTL_USART_SET_EDGE_OBSERVER(_n) AVR_IOCTL_DEF('u','s','e',(_n))

typedef struct avr_usart_edge_observer_t {
	void (*notify)(void *context, avr_cycle_count_t cycle, uint8_t sample);
	void *context;
} avr_usart_edge_observer_t;

typedef struct avr_usart_frame_t {
	uint8_t size, parity, stops, lsb_first;
} avr_usart_frame_t;

typedef struct avr_usart_t {
	avr_uart_t uart;
	avr_ioport_pin_t rx, tx, xck;
	avr_usart_edge_observer_t observer;
	uint8_t clock_gated, power_gated, sleep_gated;
	uint8_t clock_level, tx_level, last_rx, last_xck, sampled_xck;
	uint8_t tx_holding, tx_active, tx_draining, tx_index, tx_length, tx_phase;
	uint16_t tx_data, tx_symbols, tx_value;
	avr_cycle_count_t tx_bit_cycles;
	uint8_t rx_active, rx_index, rx_count, rx_shift_waiting, rx_overrun;
	uint8_t rx_samples, rx_ones, rx_sync_byte_bits;
	uint16_t rx_word, rx_shift, rx_buffer[2];
	avr_usart_frame_t rx_format;
	avr_cycle_count_t rx_sample_cycles, rx_bit_cycles;
	avr_cycle_count_t paused_tx, paused_rx, paused_monitor;
} avr_usart_t;

void avr_usart_init(avr_t *avr, avr_usart_t *usart);
void avr_usart_clock_gate(avr_usart_t *usart, uint8_t power, uint8_t sleep);

#ifdef __cplusplus
}
#endif
#endif
