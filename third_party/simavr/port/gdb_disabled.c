/* RoboMost helper has no GDB server. The AVR CPU uses only raw execution. */
#include "sim_avr.h"
#include "sim_gdb.h"
int avr_gdb_init(avr_t *avr) { (void)avr; return -1; }
void avr_deinit_gdb(avr_t *avr) { (void)avr; }
int avr_gdb_processor(avr_t *avr, int sleep) { (void)avr; (void)sleep; return 0; }
void avr_gdb_handle_watchpoints(avr_t *avr, uint16_t addr, enum avr_gdb_watch_type type) { (void)avr; (void)addr; (void)type; }
