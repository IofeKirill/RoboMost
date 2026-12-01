#include "display_bridge.h"
#include "ev3_lcd.h"
#include <string.h>

int studio_screen_present(const unsigned char *bytes, size_t size) {
    unsigned char *display;
    char empty[] = "";
    if (!bytes || size != LCD_BUFFER_SIZE)
        return -1;
    display = LcdGetDisplay();
    if (!display)
        return -1;
    memcpy(display, bytes, LCD_BUFFER_SIZE);
    // LcdGetDisplay exposes the memory but does not set its dirty flag. An empty
    // text operation marks the updated buffer without changing any pixels.
    if (!LcdText(LCD_COLOR_BLACK, 0, 0, empty))
        return -1;
    return LcdUpdate() ? 0 : -1;
}
