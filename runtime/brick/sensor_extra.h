#ifndef EV3_STUDIO_SENSOR_EXTRA_H
#define EV3_STUDIO_SENSOR_EXTRA_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Extra physical input operations. Port/channel use zero-based/one-based numbering respectively.
 * Generic I2C addresses are conventional seven-bit addresses; the bridge adds the R/W bit.
 * I2C writes consist of bytes AFTER the register byte, given as hex pairs.
 * Return channel count, or -1 with a detailed error. No operation retries indefinitely. */
int es_sensor_extra(int port, const char *type, const char *mode, int address7bit, int reg, int read_len,
                    const char *format, int powered9v, const char *write_hex, int channel, double *out,
                    int capacity);
const char *es_sensor_extra_error(void);
/* Portable byte decoder, also used by the hardware-free regression checks. */
int es_sensor_decode_values(const unsigned char *bytes, int size, const char *format, double *out,
                            int capacity);
#ifdef __cplusplus
}
#endif
#endif
