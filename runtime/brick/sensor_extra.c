/* Extra stock-firmware sensor bridge. Hardware units/protocols are documented in
 * LEGO firmware sources d_analog/d_iic and the ev3dev primary driver definitions.
 * Uses the stock device ABI, not the ev3dev filesystem or firmware. */
#define EV3_NO_CONSTRUCTORS 1
#include "sensor_extra.h"
#include "bridge.h"
#include "../vendor/c4ev3/include/ev3.h"
#include "inputs/ev3_input_uart.h"
#include "sensors/ev3_sensors.h"
#include "sensors/utility.h"
#include "contrib/lms2012/ev3_iic.h"
#include "contrib/lms2012/ev3_analog.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static char extra_error[256];
static int iic_fd = -1, dcm_fd = -1, analog_fd = -1;
static ANALOG *analog_data = NULL;
static int iic_address[4] = {-1, -1, -1, -1};
static int iic_power[4] = {-1, -1, -1, -1};
static int analog_mode[4] = {-1, -1, -1, -1};
extern DEVCON devCon;

static int error_text(const char *message) {
    snprintf(extra_error, sizeof(extra_error), "%s", message);
    return -1;
}

const char *es_sensor_extra_error(void) {
    return extra_error;
}

static int equal(const char *a, const char *b) {
    return a && b && strcmp(a, b) == 0;
}

static int decode_type(const char *format, int *width, int *is_signed, int *big, int *floating) {
    static const struct {
        const char *name;
        int bytes, sign, be, fp;
    } types[] = {{"bytes", 1, 0, 0, 0},    {"u8", 1, 0, 0, 0},        {"uint8", 1, 0, 0, 0},
                 {"i8", 1, 1, 0, 0},       {"s8", 1, 1, 0, 0},        {"int8", 1, 1, 0, 0},
                 {"u16le", 2, 0, 0, 0},    {"u16be", 2, 0, 1, 0},     {"i16le", 2, 1, 0, 0},
                 {"i16be", 2, 1, 1, 0},    {"s16le", 2, 1, 0, 0},     {"s16be", 2, 1, 1, 0},
                 {"uint16le", 2, 0, 0, 0}, {"uint16be", 2, 0, 1, 0},  {"int16le", 2, 1, 0, 0},
                 {"int16be", 2, 1, 1, 0},  {"u32le", 4, 0, 0, 0},     {"u32be", 4, 0, 1, 0},
                 {"i32le", 4, 1, 0, 0},    {"i32be", 4, 1, 1, 0},     {"s32le", 4, 1, 0, 0},
                 {"s32be", 4, 1, 1, 0},    {"uint32le", 4, 0, 0, 0},  {"uint32be", 4, 0, 1, 0},
                 {"int32le", 4, 1, 0, 0},  {"int32be", 4, 1, 1, 0},   {"f32le", 4, 0, 0, 1},
                 {"f32be", 4, 0, 1, 1},    {"float32le", 4, 0, 0, 1}, {"float32be", 4, 0, 1, 1}};

    unsigned i;
    for (i = 0; i < sizeof(types) / sizeof(types[0]); ++i)
        if (equal(format, types[i].name)) {
            *width = types[i].bytes;
            *is_signed = types[i].sign;
            *big = types[i].be;
            *floating = types[i].fp;
            return 1;
        }
    return 0;
}

int es_sensor_decode_values(const unsigned char *bytes, int size, const char *format, double *out,
                            int capacity) {
    int width, is_signed, big, floating, i, j;
    if (!bytes || !out || size < 1 || capacity < 1)
        return error_text("Empty I2C data or output buffer");
    if (!decode_type(format, &width, &is_signed, &big, &floating))
        return error_text("Unknown I2C data format");
    if (size % width)
        return error_text("I2C read length is not a multiple of the data width");
    if (size / width > capacity)
        return error_text("I2C output buffer is too small");
    for (i = 0; i < size / width; ++i) {
        uint32_t value = 0;
        for (j = 0; j < width; ++j)
            value |= (uint32_t)bytes[i * width + j] << (8 * (big ? width - 1 - j : j));
        if (floating) {
            float f;
            memcpy(&f, &value, sizeof(f));
            if (!isfinite(f))
                return error_text("I2C returned non-finite float");
            out[i] = f;
        } else if (is_signed) {
            if (width == 1)
                out[i] = (int8_t)value;
            else if (width == 2)
                out[i] = (int16_t)value;
            else
                out[i] = (int32_t)value;
        } else
            out[i] = value;
    }
    return size / width;
}

static int open_dcm(void) {
    if (dcm_fd < 0)
        dcm_fd = open("/dev/lms_dcm", O_WRONLY);
    return dcm_fd >= 0;
}

static int pin_mode(int port, int command) {
    char commands[4] = {'-', '-', '-', '-'};
    if (!open_dcm())
        return error_text("Cannot open stock sensor port control (/dev/lms_dcm)");
    commands[port] = (char)command;
    if (write(dcm_fd, commands, sizeof(commands)) != (ssize_t)sizeof(commands))
        return error_text("Cannot configure sensor port pins");
    return 1;
}

static int open_analog(void) {
    if (analog_data)
        return 1;
    analog_fd = open("/dev/lms_analog", O_RDONLY | O_SYNC);
    if (analog_fd < 0)
        return error_text("Cannot open stock analog sensor memory");
    analog_data = (ANALOG *)mmap(NULL, sizeof(ANALOG), PROT_READ, MAP_SHARED, analog_fd, 0);
    if (analog_data == MAP_FAILED) {
        analog_data = NULL;
        close(analog_fd);
        analog_fd = -1;
        return error_text("Cannot map stock analog sensor memory");
    }
    return 1;
}

static int configure_iic(int port, int address7bit, int powered9v) {
    if (address7bit < 1 || address7bit > 127)
        return error_text("I2C address must be seven-bit 1..127");
    if (iic_fd < 0)
        iic_fd = open("/dev/lms_iic", O_RDWR | O_SYNC);
    if (iic_fd < 0)
        return error_text("Cannot open stock I2C driver (/dev/lms_iic)");
    if (iic_address[port] != address7bit || iic_power[port] != powered9v ||
        devCon.Connection[port] != CONN_NXT_IIC) {
        devCon.Connection[port] = CONN_NXT_IIC;
        devCon.Type[port] = DEVICE_TYPE_IIC_UNKNOWN;
        devCon.Mode[port] = 0;
        if (ioctl(iic_fd, IIC_SET_CONN, &devCon) < 0)
            return error_text("Stock driver rejected I2C port configuration");
        if (pin_mode(port, powered9v ? '1' : '0') < 0)
            return -1;
        iic_address[port] = address7bit;
        iic_power[port] = powered9v;
        usleep(100000);
    }
    return 1;
}

static int iic_transfer(int port, int address7bit, int reg, const unsigned char *payload, int payload_size,
                        int read_length, int powered9v, unsigned char *out) {
    IICDAT request;
    int attempt;
    if (reg < 0 || reg > 255 || payload_size < 0 || payload_size > IIC_DATA_LENGTH - 2 || read_length < 0 ||
        read_length > IIC_DATA_LENGTH)
        return error_text("I2C register/packet exceeds the stock driver limits");
    if (configure_iic(port, address7bit, powered9v) < 0)
        return -1;
    memset(&request, 0, sizeof(request));
    request.Port = (DATA8)port;
    request.Repeat = 1;
    request.Time = 0;
    request.WrLng = (DATA8)(payload_size + 2);
    request.WrData[0] = (DATA8)(address7bit << 1);
    request.WrData[1] = (DATA8)reg;
    if (payload_size)
        memcpy(request.WrData + 2, payload, (size_t)payload_size);
    /* Negative RdLng tells the stock driver to preserve incoming wire byte order. */
    request.RdLng = (DATA8)-read_length;
    for (attempt = 0; attempt < 500; ++attempt) {
        request.Result = BUSY;
        if (ioctl(iic_fd, IIC_SETUP, &request) < 0)
            return error_text("I2C transaction ioctl failed");
        if (request.Result == OK) {
            if (read_length)
                memcpy(out, request.RdData, (size_t)read_length);
            return read_length;
        }
        if (request.Result == FAIL || request.Result == STOP)
            return error_text("I2C transaction failed");
        usleep(1000);
    }
    return error_text("I2C sensor did not answer within 500 ms");
}

static int parse_hex(const char *text, unsigned char *out, int capacity) {
    int high = -1, n = 0;
    const unsigned char *p = (const unsigned char *)(text ? text : "");
    for (; *p; ++p) {
        int v;
        if (isspace(*p) || *p == ',' || *p == ':' || *p == '-')
            continue;
        if (*p >= '0' && *p <= '9')
            v = *p - '0';
        else if (*p >= 'a' && *p <= 'f')
            v = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'F')
            v = *p - 'A' + 10;
        else
            return error_text("I2C write data must contain hex byte pairs");
        if (high < 0)
            high = v;
        else {
            if (n >= capacity)
                return error_text("I2C write payload is too long");
            out[n++] = (unsigned char)(high * 16 + v);
            high = -1;
        }
    }
    if (high >= 0)
        return error_text("I2C write data has an incomplete byte");
    return n;
}

int es_sensor_extra(int port, const char *type, const char *mode, int address7bit, int reg, int read_len,
                    const char *format, int powered9v, const char *write_hex, int channel, double *out,
                    int capacity) {
    int kind = -1, n = 1, raw[4] = {0}, i;
    unsigned char data[IIC_DATA_LENGTH] = {0};
    extra_error[0] = 0;
    if (port < 0 || port > 3 || !type || !mode || !out || capacity < 1)
        return error_text("Invalid sensor port or output buffer");
    if (channel < 1 || channel > 4)
        return error_text("IR channel must be 1..4");
    if (equal(type, "color")) {
        if (equal(mode, "reflected"))
            kind = 0;
        else if (equal(mode, "ambient"))
            kind = 1;
        else if (equal(mode, "color"))
            kind = 2;
        else if (equal(mode, "reflectedRaw")) {
            kind = 10;
            n = 2;
        } else if (equal(mode, "rgbRaw")) {
            kind = 3;
            n = 4;
        }
    } else if (equal(type, "ultrasonic")) {
        if (equal(mode, "distanceCm"))
            kind = 4;
        else if (equal(mode, "distanceInches"))
            kind = 11;
        else if (equal(mode, "listen"))
            kind = 12;
        else if (equal(mode, "singleCm"))
            kind = 13;
        else if (equal(mode, "singleInches"))
            kind = 14;
    } else if (equal(type, "gyro")) {
        if (equal(mode, "angle"))
            kind = 5;
        else if (equal(mode, "rate"))
            kind = 6;
        else if (equal(mode, "angleAndRate")) {
            kind = 15;
            n = 2;
        }
    } else if (equal(type, "touch")) {
        if (equal(mode, "touch"))
            kind = 8;
        else if (equal(mode, "bump"))
            return error_text("Touch bump mode is counted by the runtime sampler");
    } else if (equal(type, "ir")) {
        if (equal(mode, "proximity"))
            kind = 9;
        else if (equal(mode, "seeker")) {
            kind = 16;
            n = 2;
        } else if (equal(mode, "remote"))
            kind = 17;
        else if (equal(mode, "remoteAdvanced")) {
            DATA8 bytes[2] = {0};
            if (channel != 1)
                return error_text("EV3 IR Advanced mode supports remote channel 1 only");
            if (!SetSensor(port, EV3Ir))
                return error_text("Cannot initialize EV3 IR sensor");
            setUARTSensorHandlerMode(EV3Ir, port, EV3_IR_SENSOR_TYPE, 3);
            if (readFromUART(port, bytes, 2) != 2)
                return error_text("IR Advanced UART read failed");
            out[0] = (uint16_t)((uint8_t)bytes[0] | ((uint16_t)(uint8_t)bytes[1] << 8));
            return 1;
        }
    }
    if (kind >= 0) {
        if (n > capacity)
            return error_text("Sensor output buffer is too small");
        if (!es_sensor(port, kind, channel - 1, raw))
            return error_text("Physical sensor read failed");
        for (i = 0; i < n; ++i)
            out[i] = raw[i];
        if (equal(type, "ultrasonic") && kind != 12)
            out[0] /= 10.0;
        return n;
    }
    if (equal(type, "energy")) {
        static const char *modes[] = {"voltageIn", "currentIn", "voltageOut", "currentOut",
                                      "joule",     "wattsIn",   "wattsOut",   "all"};
        int selected = -1;
        for (i = 0; i < 8; ++i)
            if (equal(mode, modes[i]))
                selected = i;
        if (selected < 0)
            return error_text("Unknown Energy Meter mode");
        n = selected == 7 ? 7 : 1;
        if (n > capacity)
            return error_text("Energy Meter output buffer is too small");
        if (iic_transfer(port, 2, selected == 7 ? 0x0A : 0x0A + selected * 2, NULL, 0, n * 2, 0, data) < 0)
            return -1;
        for (i = 0; i < n; ++i) {
            const int index = selected == 7 ? i : selected;
            const int value = (int16_t)((uint16_t)data[i * 2] | ((uint16_t)data[i * 2 + 1] << 8));
            out[i] = index == 4 ? value : value / 1000.0;
        }
        return n;
    }
    if (equal(type, "i2c") || equal(type, "nxt_i2c")) {
        unsigned char payload[IIC_DATA_LENGTH];
        int count;
        if (!equal(mode, "normal") && !equal(mode, "9v"))
            return error_text("Unknown I2C mode");
        if (read_len < 1 || read_len > IIC_DATA_LENGTH)
            return error_text("I2C read length must be 1..32 bytes");
        count = parse_hex(write_hex, payload, IIC_DATA_LENGTH - 2);
        if (count < 0)
            return -1;
        if (iic_transfer(port, address7bit, reg, payload, count, read_len, powered9v || equal(mode, "9v"),
                         data) < 0)
            return -1;
        return es_sensor_decode_values(data, read_len, format, out, capacity);
    }
    if (equal(type, "compass") || equal(type, "nxt_compass")) {
        if (!equal(mode, "heading"))
            return error_text("Unknown HiTechnic Compass mode");
        if (iic_transfer(port, 1, 0x42, NULL, 0, 2, 0, data) < 0)
            return -1;
        if (data[0] > 179 || data[1] > 1)
            return error_text("Invalid heading from HiTechnic Compass");
        out[0] = 2 * data[0] + data[1];
        return 1;
    }
    if (equal(type, "nxt_ultrasonic")) {
        const unsigned char command = 2;
        if (!equal(mode, "distanceCm") && !equal(mode, "distanceInches"))
            return error_text("Unknown NXT ultrasonic mode");
        if (iic_transfer(port, 1, 0x41, &command, 1, 0, 0, data) < 0)
            return -1;
        usleep(30000);
        if (iic_transfer(port, 1, 0x42, NULL, 0, 1, 0, data) < 0)
            return -1;
        out[0] = equal(mode, "distanceInches") ? data[0] / 2.54 : data[0];
        return 1;
    }
    if (equal(type, "nxt_light") || equal(type, "nxt_sound")) {
        int command, level;
        if (equal(type, "nxt_light")) {
            if (!equal(mode, "reflected") && !equal(mode, "ambient"))
                return error_text("Unknown NXT light mode");
            command = equal(mode, "reflected") ? '2' : '0';
        } else {
            if (!equal(mode, "dB") && !equal(mode, "dBA"))
                return error_text("Unknown NXT sound mode");
            command = equal(mode, "dBA") ? '2' : '0';
        }
        if (open_analog() < 0)
            return -1;
        if (analog_mode[port] != command) {
            if (pin_mode(port, command) < 0)
                return -1;
            analog_mode[port] = command;
            usleep(20000);
        }
        level = analog_data->InPin1[port];
        out[0] = (4095 - level) * 100.0 / 4095.0;
        if (out[0] < 0)
            out[0] = 0;
        if (out[0] > 100)
            out[0] = 100;
        return 1;
    }
    if (equal(type, "nxt_color")) {
        int command, index = -1;
        if (equal(mode, "rgb")) {
            command = 0x0D;
            n = 4;
        } else if (equal(mode, "red")) {
            command = 0x0E;
            index = 0;
        } else if (equal(mode, "green")) {
            command = 0x0F;
            index = 1;
        } else if (equal(mode, "blue")) {
            command = 0x10;
            index = 2;
        } else if (equal(mode, "ambient")) {
            command = 0x11;
            index = 3;
        } else
            return error_text("Unknown NXT color mode");
        if (n > capacity)
            return error_text("NXT color output buffer is too small");
        if (open_analog() < 0)
            return -1;
        if (analog_data->InConn[port] != CONN_NXT_COLOR)
            return error_text("No LEGO NXT color sensor detected on this port");
        if (analog_mode[port] != command) {
            if (pin_mode(port, command) < 0)
                return -1;
            analog_mode[port] = command;
            usleep(600000);
        }
        if (index >= 0)
            out[0] = analog_data->NxtCol[port].ADRaw[index];
        else
            for (i = 0; i < 4; ++i)
                out[i] = analog_data->NxtCol[port].ADRaw[i];
        return n;
    }
    return error_text("Sensor type/mode is not supported by the stock EV3 bridge");
}
