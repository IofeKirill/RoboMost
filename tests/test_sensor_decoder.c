#include <assert.h>
#include <math.h>
#include "sensor_extra.h"

int main(void) {
    double out[8];
    unsigned char le[] = {0x34, 0x12, 0xfe, 0xff};
    assert(es_sensor_decode_values(le, 4, "u16le", out, 8) == 2 && out[0] == 4660 && out[1] == 65534);
    assert(es_sensor_decode_values(le, 4, "s16le", out, 8) == 2 && out[1] == -2);
    assert(es_sensor_decode_values(le, 4, "u16be", out, 8) == 2 && out[0] == 13330 && out[1] == 65279);
    {
        unsigned char f[] = {0, 0, 0xC0, 0x3F};
        assert(es_sensor_decode_values(f, 4, "f32le", out, 8) == 1 && out[0] == 1.5);
    }
    {
        unsigned char f[] = {0x3F, 0xC0, 0, 0};
        assert(es_sensor_decode_values(f, 4, "f32be", out, 8) == 1 && out[0] == 1.5);
    }
    {
        unsigned char f[] = {0, 0, 0x80, 0x7F};
        assert(es_sensor_decode_values(f, 4, "f32le", out, 8) == -1);
    }
    assert(es_sensor_decode_values(le, 3, "u16le", out, 8) == -1);
    assert(es_sensor_decode_values(le, 4, "u16le", out, 1) == -1);
    assert(es_sensor_decode_values(le, 4, "u16rabbit", out, 8) == -1);
    assert(es_sensor_decode_values(le, 4, "bytes", out, 8) == 4 && out[2] == 254);
    {
        unsigned char neg[] = {0xff, 0xff, 0xff, 0xff};
        assert(es_sensor_decode_values(neg, 4, "i32be", out, 8) == 1 && out[0] == -1);
    }
    return 0;
}
