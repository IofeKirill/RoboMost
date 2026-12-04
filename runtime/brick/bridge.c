/* C ABI boundary around c4ev3's stock-firmware hardware API. */
#define EV3_NO_CONSTRUCTORS 1
#include "bridge.h"
#include "../vendor/c4ev3/include/ev3.h"
#include "inputs/ev3_input.h"
#include "sensors/ev3_sensors.h"
#include "sensors/utility.h"
#include "inputs/ev3_input_uart.h"
#include "inputs/ev3_input_analog.h"
#include <math.h>
#include <unistd.h>
#include <poll.h>
#include <errno.h>
#include <contrib/bluetooth/bluetooth.h>
#include <contrib/bluetooth/rfcomm.h>
static int initialized = 0;
static SensorHandler *types[4] = {0};
static ANALOG *batteryAnalog = NULL;
static int studioServerSocket = -1;

int es_init(void) {
    if (initialized)
        return 1;
    if (access("/dev/lms_pwm", R_OK | W_OK) != 0)
        return 0;
    if (!OutputInit())
        return 0;
    if (!InputInit()) {
        OutputExit();
        return 0;
    }
    if (!SensorsInit()) {
        InputExit();
        OutputExit();
        return 0;
    }
    ButtonLedInit();
    TimerInit();
    LcdInit();
    SoundInit();
    BluetoothInit();
    initialized = 1;
    return 1;
}

void es_exit(void) {
    if (!initialized)
        return;
    OutputStop(0x0f, true);
    if (batteryAnalog) {
        munmap(batteryAnalog, sizeof(ANALOG));
        batteryAnalog = NULL;
    }
    SoundExit();
    LcdExit();
    TimerExit();
    ButtonLedExit();
    SensorsExit();
    InputExit();
    OutputExit();
    BluetoothExit();
    initialized = 0;
}

int es_motor(int port, int kind, double value, double degrees, int brake) {
    if (port < 0 || port > 3)
        return 0;
    uint8_t mask = (uint8_t)(1u << port);
    int speed = (int)lround(value);
    if (speed < -100)
        speed = -100;
    if (speed > 100)
        speed = 100;
    if (kind == 0)
        return OutputPower(mask, (int8_t)speed) && OutputStartEx(mask, 0);
    if (kind == 1)
        return OutputSpeed(mask, (int8_t)speed) && OutputStartEx(mask, 0);
    if (kind == 2) {
        speed = (int)fabs(speed);
        if (degrees < 0)
            speed = -speed;
        return OutputStepSpeedEx(mask, (int8_t)speed, 0, (int)fabs(degrees), 0, brake != 0, 0);
    }
    if (kind == 3)
        return OutputStop(mask, brake != 0);
    return 0;
}

int es_encoder(int port, int reset) {
    if (reset) {
        OutputClearCount((uint8_t)(1u << port));
        return 0;
    }
    int result = 0;
    if (!OutputGetCount((uint8_t)(1u << port), &result))
        return INT_MIN;
    return result;
}

int es_busy(int port) {
    bool busy = false;
    if (!OutputTest((uint8_t)(1u << port), &busy))
        return -1;
    return busy;
}

int es_motor_speed(int port) {
    int8_t speed = 0;
    return OutputGetActualSpeed((uint8_t)(1u << port), &speed) ? speed : INT_MIN;
}

int es_sensor(int port, int kind, int channel, int out[4]) {
    if (port < 0 || port > 3)
        return 0;
    SensorHandler *type = kind <= 3 || kind == 10                   ? EV3Color
                          : kind == 4 || (kind >= 11 && kind <= 14) ? EV3Ultrasonic
                          : (kind >= 5 && kind <= 7) || kind == 15  ? EV3Gyro
                          : kind == 8                               ? EV3Touch
                                                                    : EV3Ir;
    if (types[port] != type) {
        if (!SetSensor(port, type))
            return 0;
        types[port] = type;
    }
    switch (kind) {
    case 0:
        out[0] = ReadEV3ColorSensorReflectedLight(port);
        break;
    case 1:
        out[0] = ReadEV3ColorSensorAmbientLight(port);
        break;
    case 2:
        out[0] = (int)ReadEV3ColorSensorColor(port);
        break;
    case 3: {
        RGB rgb;
        if (ReadEV3ColorSensorColorRGB(port, &rgb) == INT_MIN)
            return 0;
        out[0] = rgb.red;
        out[1] = rgb.green;
        out[2] = rgb.blue;
        out[3] = rgb.background;
        break;
    }
    case 4:
        out[0] = ReadEV3UltrasonicSensorDistance(port, EV3_ULTRASONIC_MM);
        break;
    case 5:
        out[0] = ReadEV3GyroSensorAngle(port, 0);
        break;
    case 6:
        out[0] = ReadEV3GyroSensorRate(port, 0);
        break;
    case 7:
        /* The C++ backend owns one offset shared by angle and combined modes. */
        out[0] = ReadEV3GyroSensorAngle(port, EV3GyroNormalAngle);
        break;
    case 8:
        out[0] = ReadEV3TouchSensor(port) ? 1 : 0;
        break;
    case 9: {
        DATA8 data = 0;
        setUARTSensorHandlerMode(EV3Ir, port, EV3_IR_SENSOR_TYPE, EV3_IR_SENSOR_PROXIMITY_MODE);
        if (readFromUART(port, &data, 1) != 1)
            return 0;
        out[0] = data;
        break;
    }
    case 10: {
        RawReflect raw;
        if (ReadEV3ColorSensorRawReflectedLight(port, &raw) == INT_MIN)
            return 0;
        out[0] = raw.reflection;
        out[1] = raw.background;
        break;
    }
    case 11:
        out[0] = ReadEV3UltrasonicSensorDistance(port, EV3_ULTRASONIC_IN);
        break;
    case 12:
        out[0] = ReadEV3UltrasonicSensorListen(port);
        break;
    case 13:
    case 14: {
        const int mode =
            kind == 13 ? EV3_ULTRASONIC_SENSOR_SINGLE_MM_MODE : EV3_ULTRASONIC_SENSOR_SINGLE_IN_MODE;
        const int previous = EV3Ultrasonic->currentSensorMode[port];
        setUARTSensorHandlerMode(EV3Ultrasonic, port, EV3_ULTRASONIC_SENSOR_TYPE, mode);
        /* Changing into a single-shot mode fires once. Subsequent reads need a new trigger. */
        if (previous == mode && FireEV3UltrasonicSensor(port) == INT_MIN)
            return 0;
        if (previous == mode)
            usleep(100000);
        out[0] =
            ReadEV3UltrasonicSensorSingleDistance(port, kind == 13 ? EV3_ULTRASONIC_MM : EV3_ULTRASONIC_IN);
        break;
    }
    case 15: {
        uint8_t data[4] = {0};
        setUARTSensorHandlerMode(EV3Gyro, port, EV3_GYRO_SENSOR_TYPE, EV3_GYRO_SENSOR_ANGLE_AND_RATE_MODE);
        if (readFromUART(port, (DATA8 *)data, 4) != 4)
            return 0;
        out[0] = (int16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
        out[1] = (int16_t)((uint16_t)data[2] | ((uint16_t)data[3] << 8));
        break;
    }
    case 16: {
        DATA8 data[8] = {0};
        if (channel < 0 || channel > 3)
            return 0;
        setUARTSensorHandlerMode(EV3Ir, port, EV3_IR_SENSOR_TYPE, EV3_IR_SENSOR_SEEK_MODE);
        if (readFromUART(port, data, 8) != 8)
            return 0;
        out[0] = data[channel * 2];
        out[1] = data[channel * 2 + 1];
        if (out[1] == -128) {
            out[0] = 0;
            out[1] = 128;
        }
        break;
    }
    case 17: {
        DATA8 data[4] = {0};
        if (channel < 0 || channel > 3)
            return 0;
        setUARTSensorHandlerMode(EV3Ir, port, EV3_IR_SENSOR_TYPE, EV3_IR_SENSOR_REMOTE_MODE);
        if (readFromUART(port, data, 4) != 4)
            return 0;
        out[0] = data[channel];
        break;
    }
    default:
        return 0;
    }
    return out[0] != INT_MIN;
}

int es_guard_buttons_init(void) {
    return ButtonCoreInit();
}

void es_guard_buttons_exit(void) {
    // Full hardware teardown owns the button module once es_init has completed.
    if (!initialized)
        ButtonCoreExit();
}

void es_emergency_brake(void) {
    // OutputStop checks its driver's initialized state; this never initializes PWM.
    OutputStop(0x0f, true);
}

int es_buttons(void) {
    uint8_t states[6] = {0};
    if (!ButtonCoreReadButtons(states))
        return 0;
    int result = 0;
    for (int i = 0; i < 6; ++i)
        if (states[i])
            result |= (1 << i);
    return result;
}

void es_led(int pattern) {
    SetLedPattern((LEDPattern)pattern);
}

void es_screen(int clear, int x, int y, const char *text) {
    if (clear)
        LcdClean();
    else
        LcdText(1, (short)x, (short)y, (char *)text);
    LcdUpdate();
}

void es_tone(int hz, int ms, int volume) {
    PlayToneEx((unsigned short)hz, (unsigned short)ms, (uint8_t)volume);
}

int es_connect(const char *name) {
    return ConnectTo(name, 3);
}

int es_accept(void) {
    return WaitConnection();
}

void es_bluetooth_exit(void) {
    if (studioServerSocket >= 0) {
        close(studioServerSocket);
        studioServerSocket = -1;
    }
    BluetoothExit();
}

void es_disconnect(int connection) {
    DisconnectFrom(connection);
}

int es_motor_reverse(int port, int reversed) {
    if (port < 0 || port > 3)
        return 0;
    return OutputPolarity((uint8_t)(1u << port), reversed ? -1 : 1);
}

int es_motor_sync(int first, int second, double ratio, double speed, int kind, double amount, int brake) {
    if (first < 0 || first > 3 || second < 0 || second > 3 || first == second)
        return 0;
    const uint8_t mask = (uint8_t)((1u << first) | (1u << second));
    int turn = (int)lround(ratio * 2);
    if (first > second)
        turn = -turn;
    int power = (int)lround(speed);
    if (kind == 2 && amount < 0)
        power = -power;
    if (power > 100)
        power = 100;
    if (power < -100)
        power = -100;
    if (kind == 1)
        return OutputTimeSyncEx(mask, (int8_t)power, (short)turn, (int)amount, brake != 0, 0);
    return OutputStepSyncEx(mask, (int8_t)power, (short)turn, kind == 2 ? (int)fabs(amount) : 0, brake != 0,
                            0);
}

int es_sound_active(void) {
    return SoundTest() ? 1 : 0;
}

void es_sound_stop(void) {
    StopSound();
}

void es_sound_file(const char *path, int volume) {
    PlayFileEx((char *)path, (uint8_t)volume, false);
}

void es_sensor_invalidate(int port) {
    if (port >= 0 && port < 4)
        types[port] = 0;
}

int es_battery(double *voltage, double *current) {
    if (!voltage || !current)
        return 0;
    if (!batteryAnalog) {
        int fd = open("/dev/lms_analog", O_RDONLY | O_SYNC);
        if (fd < 0)
            return 0;
        void *memory = mmap(NULL, sizeof(ANALOG), PROT_READ, MAP_SHARED, fd, 0);
        close(fd);
        if (memory == MAP_FAILED)
            return 0;
        batteryAnalog = (ANALOG *)memory;
    }
    const volatile ANALOG *analog = batteryAnalog;
    /* Stock LEGO c_ui.c production EV3 calibration (ADC_REF=5000mV, ADC_RES=4095). */
    const double sense = (double)analog->BatteryCurrent * 5.0 / 4095.0 / 22.0;
    *current = sense / 0.11;
    *voltage = (double)analog->Cell123456 * 5.0 / 4095.0 / 0.5 + sense + 0.05;
    return isfinite(*voltage) && isfinite(*current) && *voltage > 3 && *voltage < 15 && *current >= 0 &&
           *current < 20;
}

/* Cooperative RFCOMM channel-2 accept. -2 means no peer yet, -1 means a real error. */
int es_accept_poll(int timeout_ms) {
    if (studioServerSocket < 0) {
        int fd = socket(AF_BLUETOOTH, SOCK_STREAM, BTPROTO_RFCOMM);
        if (fd < 0)
            return -1;
        struct sockaddr_rc address;
        memset(&address, 0, sizeof(address));
        address.rc_family = AF_BLUETOOTH;
        address.rc_channel = 2;
        if (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0 || listen(fd, 1) < 0) {
            close(fd);
            return -1;
        }
        int flags = fcntl(fd, F_GETFL, 0);
        if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
            close(fd);
            return -1;
        }
        studioServerSocket = fd;
    }
    struct pollfd ready;
    ready.fd = studioServerSocket;
    ready.events = POLLIN;
    ready.revents = 0;
    int result = poll(&ready, 1, timeout_ms);
    if (result == 0 || (result < 0 && errno == EINTR))
        return -2;
    if (result < 0 || (ready.revents & (POLLERR | POLLHUP | POLLNVAL)))
        return -1;
    int connection = accept(studioServerSocket, NULL, NULL);
    if (connection < 0)
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? -2 : -1;
    return connection;
}
