#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int es_init(void);
void es_exit(void);
int es_motor(int port, int kind, double value, double degrees, int brake);
int es_encoder(int port, int reset);
int es_busy(int port);
int es_motor_speed(int port); // actual firmware speed percentage, INT_MIN on error
int es_sensor(int port, int kind, int channel, int result[4]);
int es_buttons(void);
// Lifecycle guard: initialize only the non-consuming physical button mapping.
int es_guard_buttons_init(void);
void es_guard_buttons_exit(void);
void es_emergency_brake(void);
void es_led(int pattern);
void es_screen(int clear, int x, int y, const char *text);
void es_tone(int hz, int ms, int volume);
int es_connect(const char *name);
int es_accept(void);
int es_accept_poll(int timeout_ms);
void es_bluetooth_exit(void);
void es_disconnect(int connection);
#ifdef __cplusplus
}
#endif
#ifdef __cplusplus
extern "C" {
#endif
int es_motor_reverse(int port, int reversed);
int es_motor_sync(int first, int second, double ratio, double speed, int kind, double amount, int brake);
int es_sound_active(void);
void es_sound_stop(void);
void es_sound_file(const char *path, int volume);
int es_battery(double *voltage, double *current);
void es_sensor_invalidate(int port);
#ifdef __cplusplus
}
#endif
