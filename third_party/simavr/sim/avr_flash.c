/*
	avr_flash.c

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
#include "avr_flash.h"

// ATmega328P registers and partitions (DS42735, boot loader support).
enum {
	EECR_328P = 0x3f,
	MCUCR_328P = 0x55,
	EEPE = 0x02,
	IVCE = 0x01,
	IVSEL = 0x02,
	MCUCR_POWER_BITS = 0x70,
	SPMEN = 0x01,
	PGERS = 0x02,
	PGWRT = 0x04,
	BLBSET = 0x08,
	RWWSRE = 0x10,
	SIGRD = 0x20,
	RWWSB = 0x40,
	SPMIE = 0x80,
	SPM_COMMAND = 0x3f,
	BLB01 = 0x04,
	BLB02 = 0x08,
	BLB11 = 0x10,
	BLB12 = 0x20,
	LOCK_BITS = 0x3f,
	NRWW_START = 0x7000,
	FLASH_PROGRAM_US = 4100,
};

#define AVR_IOCTL_FLASH_BOOT_FUSES AVR_IOCTL_DEF('f','b','o','t')

static void avr_flash_update_irq(avr_t *avr, avr_flash_t *p)
{
	if ((avr->data[p->r_spm] & (SPMIE | SPMEN)) == SPMIE && !(avr->data[EECR_328P] & EEPE))
		avr_raise_interrupt(avr, &p->flash);
	else if (p->flash.pending)
		avr_clear_interrupt(avr, &p->flash);
}

static void avr_flash_ready_return(avr_irq_t *irq, uint32_t value, void *param)
{
	avr_flash_t *p = param;
	if (!value)
		avr_flash_update_irq(p->io.avr, p);
}

static avr_cycle_count_t avr_progen_clear(struct avr_t * avr, avr_cycle_count_t when, void * param)
{
	avr_flash_t * p = (avr_flash_t *)param;
	if (avr->flash_controller) {
		avr->data[p->r_spm] &= ~SPM_COMMAND;
		avr_flash_update_irq(avr, p);
		return 0;
	}
	avr_regbit_clear(p->io.avr, p->selfprgen);
	AVR_LOG(avr, LOG_WARNING, "FLASH: avr_progen_clear - SPM not received, clearing PRGEN bit\n");
	return 0;
}


static void avr_flash_write(avr_t * avr, avr_io_addr_t addr, uint8_t v, void * param)
{
	avr_flash_t * p = (avr_flash_t *)param;

	if (avr->flash_controller) {
		const uint8_t status = avr->data[addr] & RWWSB;
		if (p->programming_command) {
			avr_core_watch_write(avr, addr, status | p->programming_command | (v & SPMIE));
		} else {
			avr_cycle_timer_cancel(avr, avr_progen_clear, p);
			const uint8_t command = (v & SPMEN) && !(avr->data[EECR_328P] & EEPE) ?
				v & SPM_COMMAND : 0;
			avr_core_watch_write(avr, addr, status | command | (v & SPMIE));
			if (command) {
				p->command_cycle = avr->cycle;
				avr_cycle_timer_register(avr, 4, avr_progen_clear, p);
			}
		}
		avr_flash_update_irq(avr, p);
		return;
	}

	avr_core_watch_write(avr, addr, v);

//	printf("** avr_flash_write %02x\n", v);

	if (avr_regbit_get(avr, p->selfprgen))
		avr_cycle_timer_register(avr, 4, avr_progen_clear, p); // 4 cycles is very little!
}

static void avr_flash_clear_temppage(avr_flash_t *p)
{
	for (int i = 0; i < p->spm_pagesize / 2; i++) {
		p->tmppage[i] = 0xffff;
		p->tmppage_used[i] = 0;
	}
}

static avr_cycle_count_t avr_flash_program_complete(avr_t *avr, avr_cycle_count_t when, void *param)
{
	avr_flash_t *p = param;
	uint8_t *page = avr->flash + p->page_address;
	switch (p->programming_command) {
	case SPMEN | PGERS:
		memset(page, 0xff, p->spm_pagesize);
		break;
	case SPMEN | PGWRT:
		for (unsigned i = 0; i < p->spm_pagesize / 2; ++i) {
			page[2 * i] &= (uint8_t)p->tmppage[i];
			page[2 * i + 1] &= p->tmppage[i] >> 8;
		}
		if (avr->codeend < p->page_address + p->spm_pagesize)
			avr->codeend = p->page_address + p->spm_pagesize;
		avr_flash_clear_temppage(p);
		break;
	case SPMEN | BLBSET:
		avr->lockbits &= p->lock_value;
		break;
	}
	p->programming_command = 0;
	avr->flash_stall_until = 0;
	avr->data[p->r_spm] &= ~SPM_COMMAND;
	avr_flash_update_irq(avr, p);
	return 0;
}

static void avr_flash_schedule(avr_t *avr, avr_flash_t *p)
{
	const avr_cycle_count_t cycles = (p->programming_ticks + p->clock_divider - 1) / p->clock_divider;
	p->programming_cycle = avr->cycle;
	if (p->page_address >= NRWW_START && p->programming_command != (SPMEN | BLBSET))
		avr->flash_stall_until = avr->cycle + cycles;
	avr_cycle_timer_register(avr, cycles, avr_flash_program_complete, p);
}

void avr_flash_set_clock(avr_t *avr, uint32_t oscillator_hz, uint16_t divider)
{
	avr_flash_t *p = avr->flash_controller;
	if (!p)
		return;
	const uint16_t previous = p->clock_divider;
	p->oscillator_hz = oscillator_hz;
	p->clock_divider = divider;
	if (!p->programming_command || previous == divider)
		return;

	const avr_cycle_count_t elapsed = avr->cycle - p->programming_cycle;
	avr_cycle_timer_cancel(avr, avr_flash_program_complete, p);
	if (elapsed >= (p->programming_ticks + previous - 1) / previous) {
		avr_flash_program_complete(avr, avr->cycle, p);
		return;
	}
	p->programming_ticks -= elapsed * previous;
	avr_flash_schedule(avr, p);
}

int avr_flash_programming_busy(avr_t *avr)
{
	const avr_flash_t *p = avr->flash_controller;
	return p && p->programming_command;
}

void avr_flash_eeprom_busy_changed(avr_t *avr, int busy)
{
	avr_flash_t *p = avr->flash_controller;
	if (!p)
		return;
	if (busy) {
		avr_flash_clear_temppage(p);
		avr_cycle_timer_cancel(avr, avr_progen_clear, p);
		avr->data[p->r_spm] &= ~SPM_COMMAND;
	}
	avr_flash_update_irq(avr, p);
}

static void avr_flash_start(avr_t *avr, avr_flash_t *p, uint8_t command, avr_flashaddr_t page)
{
	p->programming_command = command;
	p->page_address = page;
	p->lock_value = avr->data[0] | (uint8_t)~LOCK_BITS;
	if (command != (SPMEN | BLBSET) && page < NRWW_START)
		avr->data[p->r_spm] |= RWWSB;
	const uint32_t frequency = p->oscillator_hz ? p->oscillator_hz : avr->frequency;
	p->programming_ticks = ((avr_cycle_count_t)frequency * FLASH_PROGRAM_US + 999999) / 1000000;
	avr_flash_schedule(avr, p);
}

static void avr_flash_spm_328p(avr_t *avr, avr_flash_t *p, avr_flashaddr_t z, uint16_t word)
{
	const uint8_t command = avr->data[p->r_spm] & SPM_COMMAND;
	if (!(command & SPMEN) || p->programming_command)
		return;
	avr_cycle_timer_cancel(avr, avr_progen_clear, p);

	if (avr->pc >= p->boot_start) {
		const avr_flashaddr_t page = (z & avr->flashend) & ~(p->spm_pagesize - 1);
		const uint8_t write_lock = page >= p->boot_start ? BLB11 : BLB01;
		switch (command) {
		case SPMEN | PGERS:
		case SPMEN | PGWRT:
			if (avr->lockbits & write_lock) {
				avr_flash_start(avr, p, command, page);
				return;
			}
			break;
		case SPMEN | BLBSET:
			avr_flash_start(avr, p, command, 0);
			return;
		case SPMEN | RWWSRE:
			avr_flash_clear_temppage(p);
			avr->data[p->r_spm] &= ~RWWSB;
			break;
		case SPMEN: {
			const unsigned slot = (z & (p->spm_pagesize - 1)) >> 1;
			if (!p->tmppage_used[slot]) {
				p->tmppage[slot] = word;
				p->tmppage_used[slot] = 1;
			}
			avr->data[p->r_spm] &= ~RWWSB;
			break;
		}
		}
	}
	avr_progen_clear(avr, avr->cycle, p);
}

int avr_flash_fetch_blocked(avr_t *avr, avr_flashaddr_t address)
{
	return address < NRWW_START && (avr->data[avr->flash_controller->r_spm] & RWWSB);
}

uint8_t avr_flash_read_lpm(avr_t *avr, avr_flashaddr_t address)
{
	avr_flash_t *p = avr->flash_controller;
	if (!p)
		return address <= avr->flashend ? avr->flash[address] : 0xff;

	const uint8_t command = avr->data[p->r_spm] & SPM_COMMAND;
	if (!p->programming_command && avr->cycle - p->command_cycle <= 3 &&
		(command == (SPMEN | BLBSET) || command == (SPMEN | SIGRD))) {
		avr_cycle_timer_cancel(avr, avr_progen_clear, p);
		avr_progen_clear(avr, avr->cycle, p);
		if (command & SIGRD) {
			if (address == 1)
				return AVR_ATMEGA328P_OSCCAL_DEFAULT;
			return address <= 4 && !(address & 1) ? avr->signature[address >> 1] : 0xff;
		}
		switch (address) {
		case 0: return avr->fuse[AVR_FUSE_LOW];
		case 1: return avr->lockbits | (uint8_t)~LOCK_BITS;
		case 2: return avr->fuse[AVR_FUSE_EXT] | 0xf8;
		case 3: return avr->fuse[AVR_FUSE_HIGH];
		default: return 0xff;
		}
	}

	address &= avr->flashend;
	const int pc_in_boot = avr->pc >= p->boot_start;
	const int address_in_boot = address >= p->boot_start;
	if (avr_flash_fetch_blocked(avr, address) ||
		(pc_in_boot != address_in_boot && !(avr->lockbits & (address_in_boot ? BLB12 : BLB02))))
		return 0xff;
	return avr->flash[address];
}

static avr_cycle_count_t avr_flash_ivce_clear(avr_t *avr, avr_cycle_count_t when, void *param)
{
	avr->data[MCUCR_328P] &= ~IVCE;
	return 0;
}

static void avr_flash_mcucr_write(avr_t *avr, avr_io_addr_t addr, uint8_t v, void *param)
{
	avr_flash_t *p = param;
	const int unlocked = avr->cycle < p->ivce_until;
	uint8_t ivce = 0;
	if (v & IVCE) {
		if (!unlocked) {
			p->ivce_until = avr->cycle + 4;
			avr_cycle_timer_register(avr, 4, avr_flash_ivce_clear, p);
		}
		ivce = IVCE;
	} else if (unlocked) {
		avr_cycle_timer_cancel(avr, avr_flash_ivce_clear, p);
		p->ivce_until = 0;
		avr->interrupt_vector_base = v & IVSEL ? p->boot_start : 0;
		// Inhibit service through the instruction following the vector change.
		avr->interrupt_vector_hold = 2;
	}
	avr_core_watch_write(avr, addr, (v & MCUCR_POWER_BITS) | ivce |
		(avr->interrupt_vector_base ? IVSEL : 0));
}

int avr_flash_interrupt_blocked(avr_t *avr)
{
	const avr_flash_t *p = avr->flash_controller;
	if (avr->cycle < p->ivce_until || avr->interrupt_vector_hold ||
		avr->cycle < avr->flash_stall_until)
		return 1;
	if (avr->interrupt_vector_base)
		return avr->pc < p->boot_start && !(avr->lockbits & BLB02);
	return avr->pc >= p->boot_start && !(avr->lockbits & BLB12);
}

static void avr_flash_configure_boot(avr_t *avr, avr_flash_t *p, uint8_t honor_boot_reset)
{
	const unsigned size_select = (avr->fuse[AVR_FUSE_HIGH] >> 1) & 3;
	p->boot_start = avr->flashend + 1 - (4096u >> size_select);
	avr->reset_pc = honor_boot_reset && !(avr->fuse[AVR_FUSE_HIGH] & 1) ? p->boot_start : 0;
	avr->pc = avr->reset_pc;

	if (!avr->flash_controller) {
		p->clock_divider = 1;
		avr->flash_controller = p;
		avr_register_io_write(avr, MCUCR_328P, avr_flash_mcucr_write, p);
		avr_irq_register_notify(p->flash.irq + AVR_INT_IRQ_RUNNING, avr_flash_ready_return, p);
	}
}

void avr_flash_apply_boot_fuses(avr_t *avr, uint8_t honor_boot_reset)
{
	if (avr->flashend == 0x7fff && avr->signature[0] == 0x1e &&
		avr->signature[1] == 0x95 && avr->signature[2] == 0x0f)
		avr_ioctl(avr, AVR_IOCTL_FLASH_BOOT_FUSES, &honor_boot_reset);
}

static int avr_flash_ioctl(struct avr_io_t * port, uint32_t ctl, void * io_param)
{
	avr_flash_t * p = (avr_flash_t *)port;
	avr_t * avr = p->io.avr;

	if (ctl == AVR_IOCTL_FLASH_BOOT_FUSES) {
		avr_flash_configure_boot(avr, p, *(uint8_t *)io_param);
		return 0;
	}
	if (ctl != AVR_IOCTL_FLASH_SPM)
		return -1;

	avr_flashaddr_t z = avr->data[R_ZL] | (avr->data[R_ZH] << 8);
	if (avr->rampz)
		z |= avr->data[avr->rampz] << 16;
	uint16_t r01 = avr->data[0] | (avr->data[1] << 8);

	if (avr->flash_controller) {
		avr_flash_spm_328p(avr, p, z, r01);
		return 0;
	}
//	printf("AVR_IOCTL_FLASH_SPM %02x Z:%04x R01:%04x\n", avr->data[p->r_spm], z,r01);
	if (avr_regbit_get(avr, p->selfprgen)) {
		avr_cycle_timer_cancel(avr, avr_progen_clear, p);

		if (avr_regbit_get(avr, p->pgers)) {
			z &= ~1;
			AVR_LOG(avr, LOG_TRACE, "FLASH: Erasing page %04x (%d)\n", (z / p->spm_pagesize), p->spm_pagesize);
			for (int i = 0; i < p->spm_pagesize; i++)
				avr->flash[z++] = 0xff;
		} else if (avr_regbit_get(avr, p->pgwrt)) {
			z &= ~(p->spm_pagesize - 1);
			AVR_LOG(avr, LOG_TRACE, "FLASH: Writing page %04x (%d)\n", (z / p->spm_pagesize), p->spm_pagesize);
			for (int i = 0; i < p->spm_pagesize / 2; i++) {
				avr->flash[z++] = p->tmppage[i];
				avr->flash[z++] = p->tmppage[i] >> 8;
			}
			avr_flash_clear_temppage(p);
		} else if (avr_regbit_get(avr, p->blbset)) {
			AVR_LOG(avr, LOG_TRACE, "FLASH: Setting lock bits (ignored)\n");
		} else if (p->flags & AVR_SELFPROG_HAVE_RWW && avr_regbit_get(avr, p->rwwsre)) {
			avr_flash_clear_temppage(p);
		} else {
			AVR_LOG(avr, LOG_TRACE, "FLASH: Writing temppage %08x (%04x)\n", z, r01);
			z >>= 1;
			if (!p->tmppage_used[z % (p->spm_pagesize / 2)]) {
				p->tmppage[z % (p->spm_pagesize / 2)] = r01;
				p->tmppage_used[z % (p->spm_pagesize / 2)] = 1;
			}
		}
	}
	avr_regbit_clear(avr, p->selfprgen);
	return 0;
}

static void
avr_flash_reset(avr_io_t * port)
{
	avr_flash_t * p = (avr_flash_t *) port;

	if (p->programming_command) {
		avr_cycle_timer_cancel(port->avr, avr_flash_program_complete, p);
		avr_flash_program_complete(port->avr, port->avr->cycle, p);
	}
	p->ivce_until = 0;
	avr_flash_clear_temppage(p);
}

static void
avr_flash_dealloc(struct avr_io_t * port)
{
	avr_flash_t * p = (avr_flash_t *) port;

	if (p->tmppage)
		free(p->tmppage);

	if (p->tmppage_used)
		free(p->tmppage_used);
}

static	avr_io_t	_io = {
	.kind = "flash",
	.ioctl = avr_flash_ioctl,
	.reset = avr_flash_reset,
	.dealloc = avr_flash_dealloc,
};

void avr_flash_init(avr_t * avr, avr_flash_t * p)
{
	p->io = _io;
//	printf("%s init SPM %04x\n", __FUNCTION__, p->r_spm);

	if (!p->tmppage)
		p->tmppage = malloc(p->spm_pagesize);

	if (!p->tmppage_used)
		p->tmppage_used = malloc(p->spm_pagesize / 2);

	avr_register_io(avr, &p->io);
	avr_register_vector(avr, &p->flash);

	avr_register_io_write(avr, p->r_spm, avr_flash_write, p);
}
